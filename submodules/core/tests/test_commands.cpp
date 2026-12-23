#include "workspace_support.h"

namespace
{
class Commands : public WorkspaceTest
{
protected:
    void change(const model::PhotoId & photo, model::EditPatch patch)
    {
        core::apply(*workspace, photo, std::move(patch), Operation::SetSeveral, Actor::User, nullptr);
    }

    CommandResult copy(std::set<model::ParamId> settings)
    {
        Outcome outcome;
        core::copySettings(*workspace, A, B, std::move(settings), Actor::Ai, outcome.done());
        settle();
        return outcome.result.value().value();
    }

    Outcome pick(model::Point point, const Eigen::Vector3f & colour)
    {
        Outcome outcome;
        core::setWhiteBalanceFromPoint(*workspace, A, loaded(A).revision(), point, 0.01f, Actor::Ai, outcome.done());
        settle();
        if (!renderer->probes.empty())
            renderer->probes.back().done(colour);
        settle();
        return outcome;
    }
};
}

TEST_F(Commands, ResultHoldsTheRevision)
{
    const uint64_t before = loaded(A).revision();
    Outcome changed, same, rejected;
    setExposure(A, 1.0f, changed.done());
    setExposure(A, 1.0f, same.done());
    setExposure(A, 100.0f, rejected.done());
    settle();
    EXPECT_EQ(changed.result->value(), (CommandResult{true, before + 1}));
    EXPECT_EQ(same.result->value(), (CommandResult{false, before + 1}));
    EXPECT_EQ(rejected.error(), ErrorCode::InvalidValue);
}

TEST_F(Commands, UndoRedoAndGoTo)
{
    setExposure(A, 1.0f);
    setExposure(A, 2.0f);
    core::undo(*workspace, A, nullptr);
    core::undo(*workspace, A, nullptr);
    core::redo(*workspace, A, nullptr);
    settle();
    EXPECT_EQ(workspace->find(A)->state()->tone.exposure, 1.0f);
    Outcome there, nowhere;
    core::goTo(*workspace, A, 2, there.done());
    core::goTo(*workspace, A, 3, nowhere.done());
    settle();
    EXPECT_TRUE(there.result->value().changed);
    EXPECT_EQ(nowhere.error(), ErrorCode::InvalidValue);
    EXPECT_EQ(workspace->find(A)->state()->tone.exposure, 2.0f);
}

TEST_F(Commands, CommitOfAnEndedSessionIsReported)
{
    loaded(A);
    auto session = std::make_shared<core::EditSession>(workspace->begin(A, param::exposure, Actor::User).value());
    Outcome first, second, none, cancelled;
    core::commit(*workspace, session, first.done());
    settle();
    core::commit(*workspace, session, second.done());
    core::commit(*workspace, nullptr, none.done());
    session = std::make_shared<core::EditSession>(workspace->begin(A, param::exposure, Actor::User).value());
    core::commit(*workspace, session, cancelled.done());
    session->cancel();
    settle();
    EXPECT_FALSE(first.result->value().changed);
    for (const Outcome * outcome : {&second, &none, &cancelled})
        EXPECT_EQ(outcome->error(), ErrorCode::Cancelled);
}

TEST_F(Commands, CopiesOnlyTheChosenSettings)
{
    const color::ToneCurve curve{{{0.0f, 0.1f}, {1.0f, 0.9f}}};
    change(A, {{{param::exposure, 1.0f}, {param::shadows, 20.0f}, {param::tone_curve, curve},
                {param::temperature, 4000.0f}, {param::tint, 5.0f}, {param::profile, "Neutral look@1"}}});
    change(B, {{{param::exposure, -1.0f}}});
    settle();
    EXPECT_TRUE(copy({param::shadows, param::tone_curve}).changed);
    const core::Document & b = *workspace->find(B);
    EXPECT_EQ(b.state()->tone.exposure, -1.0f);
    EXPECT_EQ(b.state()->tone.shadows, 20.0f);
    EXPECT_EQ(b.state()->tone.curve, curve);
    EXPECT_FALSE(b.state()->white_balance.custom);
    EXPECT_EQ(b.state()->profile, STANDARD.id);
    EXPECT_EQ(b.history().current().actor, Actor::Ai);

    const CommandResult rest = copy({param::exposure, param::white_balance_mode, param::profile});
    EXPECT_TRUE(rest.skipped.empty());
    EXPECT_EQ(*workspace->find(B)->state(), *workspace->find(A)->state());
    EXPECT_EQ(workspace->find(B)->history().entries().size(), 4u);
}

TEST_F(Commands, CopiesAsShotAsTheModeAndNumbersOutsideTheRanges)
{
    source->photos[A].as_shot_neutral = Eigen::Vector3f(0.2f, 1.0f, 0.2f);
    change(B, {{{param::temperature, 4000.0f}}});
    copy({param::temperature});
    EXPECT_FALSE(workspace->find(B)->state()->white_balance.custom);

    change(A, {{{param::white_balance_mode, "custom"}}});
    settle();
    ASSERT_GT(std::abs(workspace->find(A)->state()->white_balance.custom->tint), 100.0f);
    EXPECT_TRUE(copy({param::tint}).changed);
    EXPECT_EQ(workspace->find(B)->state()->white_balance, workspace->find(A)->state()->white_balance);
}

TEST_F(Commands, ProfileIsSkippedBetweenDifferentCameras)
{
    source->photos[B].metadata.model = "ILCE-7M3";
    workspace->setProfileStore(store({}));
    change(A, {{{param::exposure, 1.0f}}});
    settle();
    ASSERT_EQ(workspace->find(A)->state()->profile, core::APPROXIMATE_PROFILE);
    const CommandResult result = copy({param::profile, param::exposure});
    EXPECT_TRUE(result.changed);
    EXPECT_EQ(result.skipped, std::vector{param::profile});
    EXPECT_EQ(workspace->find(B)->state()->tone.exposure, 1.0f);
}

TEST_F(Commands, ApproximateProfileIsCopiedBetweenPhotosOfOneCamera)
{
    source->photos[B].own_profiles = {cameraProfile()};
    source->photos[B].own_profiles[0].name = "another";
    change(A, {{{param::profile, "approximate@1"}}});
    const CommandResult result = copy({param::profile});
    EXPECT_TRUE(result.changed);
    EXPECT_TRUE(result.skipped.empty());
    EXPECT_EQ(workspace->find(B)->state()->profile, core::APPROXIMATE_PROFILE);
}

TEST_F(Commands, PickedPointIsConvertedToTheSensorAndMakesItNeutral)
{
    source->photos[A].orientation = color::Orientation::Rotate90;
    source->photos[A].sensor.linearization.active_area = {0, 0, 600, 400};
    const Eigen::Vector3f neutral = *source->photos[A].as_shot_neutral;
    const Outcome outcome = pick({0.2f, 0.7f}, neutral);
    ASSERT_TRUE(outcome.succeeded());
    EXPECT_FLOAT_EQ(renderer->probes[0].point.x, 0.7f);
    EXPECT_FLOAT_EQ(renderer->probes[0].point.y, 0.8f);

    const core::Document & a = *workspace->find(A);
    const color::ColorTemperature as_shot = a.profiles().whiteBalance(*a.history().entries()[0].state);
    EXPECT_EQ(a.state()->white_balance.custom,
              (model::WhiteBalance::Custom{as_shot.temperature(), as_shot.tint()}));
    EXPECT_EQ(a.history().current().actor, Actor::Ai);
}

TEST_F(Commands, BadPointsAreRejected)
{
    for (const float bad : {-0.1f, 1.1f, std::numeric_limits<float>::quiet_NaN()})
        EXPECT_EQ(pick({0.5f, bad}, {}).error(), ErrorCode::InvalidValue);
    EXPECT_TRUE(renderer->probes.empty());
    EXPECT_EQ(pick({0.5f, 0.5f}, {0.0f, 1.0f, 0.5f}).error(), ErrorCode::InvalidValue);
    EXPECT_EQ(workspace->find(A)->history().entries().size(), 1u);
}

TEST_F(Commands, FailedProbeIsReportedAndTheQueueGoesOn)
{
    Outcome picker, after;
    core::setWhiteBalanceFromPoint(*workspace, A, loaded(A).revision(), {0.5f, 0.5f}, 0.01f, Actor::User,
                                   picker.done());
    setExposure(A, 1.0f, after.done());
    settle();
    renderer->probes.at(0).done(std::unexpected(model::Error{ErrorCode::GpuFailure, "lost"}));
    settle();
    EXPECT_EQ(picker.error(), ErrorCode::GpuFailure);
    EXPECT_TRUE(after.succeeded());
}

TEST_F(Commands, CropIsAPartOfTheImageTheRevisionShowed)
{
    source->photos[A].orientation = color::Orientation::Rotate90;
    const uint64_t uncropped = loaded(A).revision();
    Outcome first, outdated, outside, second;
    core::setCrop(*workspace, A, uncropped, {0.0f, 0.0f, 1.0f, 0.5f}, Actor::Ai, first.done());
    core::setCrop(*workspace, A, uncropped, {0.0f, 0.0f, 0.5f, 0.5f}, Actor::Ai, outdated.done());
    settle();
    EXPECT_TRUE(first.succeeded());
    EXPECT_EQ(outdated.error(), ErrorCode::StaleRevision);
    const core::Document & a = *workspace->find(A);
    EXPECT_EQ(a.state()->framing.crop, (color::Crop{0.0f, 0.0f, 0.5f, 1.0f}));
    EXPECT_EQ(a.imageSize(), (model::Size{4000, 3000}));

    core::setCrop(*workspace, A, a.revision(), {0.6f, 0.0f, 0.5f, 0.5f}, Actor::Ai, outside.done());
    core::setCrop(*workspace, A, a.revision(), {0.5f, 0.5f, 0.5f, 0.5f}, Actor::Ai, second.done());
    settle();
    EXPECT_EQ(outside.error(), ErrorCode::InvalidValue);
    EXPECT_EQ(a.state()->framing.crop, (color::Crop{0.25f, 0.0f, 0.25f, 0.5f}));
}

TEST_F(Commands, PickedPointIsOnTheCroppedAndTurnedImage)
{
    change(A, {{{param::crop, color::Crop{0.5f, 0.5f, 0.5f, 0.5f}}, {param::turn, "180"}}});
    pick({0.1f, 0.2f}, {0.6f, 1.0f, 0.5f});
    ASSERT_EQ(renderer->probes.size(), 1u);
    EXPECT_FLOAT_EQ(renderer->probes[0].point.x, 0.95f);
    EXPECT_FLOAT_EQ(renderer->probes[0].point.y, 0.9f);
}
