#include "test_support.h"
#include <limits>
#include <optional>

using Custom = model::WhiteBalance::Custom;

TEST(EditSession, CommitAddsOneEntryForAllValues)
{
    const auto photo = document();
    core::EditSession session = photo->begin(param::exposure, Actor::User);
    ASSERT_TRUE(session.set(param::exposure, 0.5f));
    ASSERT_TRUE(session.set(param::exposure, 0.7f));
    ASSERT_TRUE(session.set(param::shadows, 10.0f));
    EXPECT_EQ(photo->history().entries().size(), 1u);
    EXPECT_EQ(session.commit(), CommitResult::Added);

    ASSERT_EQ(photo->history().entries().size(), 2u);
    EXPECT_EQ(photo->history().current().label, "Exposure");
    EXPECT_EQ(photo->state()->tone.exposure, 0.7f);
    EXPECT_EQ(photo->state()->tone.shadows, 10.0f);
}

TEST(EditSession, CommitWithoutChangeAddsNoEntry)
{
    const auto photo = document();
    EXPECT_EQ(photo->begin(param::exposure, Actor::User).commit(), CommitResult::NothingChanged);
    core::EditSession session = photo->begin(param::exposure, Actor::User);
    ASSERT_TRUE(session.set(param::exposure, 0.5f));
    ASSERT_TRUE(session.set(param::exposure, 0.0f));
    EXPECT_EQ(session.commit(), CommitResult::NothingChanged);
    EXPECT_EQ(photo->history().entries().size(), 1u);
    EXPECT_EQ(photo->revision(), 1u);
}

TEST(EditSession, CancelDropsTheValues)
{
    const auto photo = document();
    core::EditSession session = photo->begin(param::exposure, Actor::User);
    ASSERT_TRUE(session.set(param::exposure, 0.5f));
    session.cancel();
    EXPECT_EQ(photo->openSessions(), 0u);
    EXPECT_EQ(photo->history().entries().size(), 1u);
    EXPECT_EQ(photo->state()->tone.exposure, 0.0f);
}

TEST(EditSession, DestroyedWithoutCommitIsCancelled)
{
    const auto photo = document();
    {
        core::EditSession session = photo->begin(param::exposure, Actor::User);
        ASSERT_TRUE(session.set(param::exposure, 0.5f));
        EXPECT_EQ(photo->openSessions(), 1u);
    }
    EXPECT_EQ(photo->openSessions(), 0u);
    EXPECT_EQ(photo->history().entries().size(), 1u);
}

TEST(EditSession, NothingWorksAfterTheEnd)
{
    const auto photo = document();
    core::EditSession session = photo->begin(param::exposure, Actor::User);
    ASSERT_TRUE(session.set(param::exposure, 0.5f));
    ASSERT_TRUE(session.commit());
    EXPECT_FALSE(session.isOpen());
    EXPECT_EQ(session.set(param::exposure, 0.7f).error().code, ErrorCode::Cancelled);
    EXPECT_EQ(session.commit().error().code, ErrorCode::Cancelled);
    EXPECT_EQ(session.preview(), nullptr);
    session.cancel();
    EXPECT_EQ(photo->openSessions(), 0u);
    EXPECT_EQ(photo->history().entries().size(), 2u);
}

TEST(EditSession, CanBeMoved)
{
    const auto photo = document();
    std::optional<core::EditSession> session = photo->begin(param::exposure, Actor::User);
    ASSERT_TRUE(session->set(param::exposure, 0.5f));
    session = photo->begin(param::exposure, Actor::User);
    EXPECT_EQ(photo->openSessions(), 1u);
    EXPECT_TRUE(session->patch().values.empty());
    ASSERT_TRUE(session->set(param::shadows, 7.0f));
    core::EditSession moved = std::move(*session);
    EXPECT_FALSE(session->isOpen());
    session.reset();
    EXPECT_EQ(moved.commit(), CommitResult::Added);
    EXPECT_EQ(photo->state()->tone.exposure, 0.0f);
    EXPECT_EQ(photo->state()->tone.shadows, 7.0f);
}

TEST(EditSession, HoldsOnlyTheValuesThatWereSet)
{
    const auto photo = document();
    core::EditSession session = photo->begin(param::temperature, Actor::User);
    ASSERT_TRUE(session.set(param::temperature, 4000));
    session.preview();
    EXPECT_EQ(session.patch(), (model::EditPatch{{{param::temperature, 4000.0f}}}));
}

TEST(EditSession, RejectedValueKeepsTheEarlierOne)
{
    const auto photo = document();
    core::EditSession session = photo->begin(param::exposure, Actor::User);
    ASSERT_TRUE(session.set(param::exposure, 0.5f));
    EXPECT_EQ(session.set(param::exposure, 11.0f).error().code, ErrorCode::InvalidValue);
    EXPECT_EQ(session.set(param::exposure, std::numeric_limits<float>::quiet_NaN()).error().code,
              ErrorCode::InvalidValue);
    EXPECT_EQ(session.set(param::exposure, "1").error().code, ErrorCode::InvalidValue);
    EXPECT_EQ(session.set(param::tone_curve, color::ToneCurve{{{0.5f, 0.5f}}}).error().code, ErrorCode::InvalidValue);
    EXPECT_EQ(session.set(param::profile, "Unknown@1").error().code, ErrorCode::ProfileMissing);
    ASSERT_TRUE(session.commit());
    EXPECT_EQ(photo->state()->tone.exposure, 0.5f);
}

TEST(EditSession, HalfSetWhiteBalanceTakesTheOtherValueAtCommit)
{
    const auto photo = document();
    const color::ColorTemperature as_shot = photo->profiles().whiteBalance(*photo->state());
    core::EditSession temperature = photo->begin(param::temperature, Actor::User);
    ASSERT_TRUE(temperature.set(param::temperature, 4000.0f));
    core::EditSession tint = photo->begin(param::tint, Actor::User);
    ASSERT_TRUE(tint.set(param::tint, 12.0f));

    EXPECT_EQ(temperature.preview()->white_balance.custom, (Custom{4000.0f, as_shot.tint()}));
    EXPECT_EQ(tint.preview()->white_balance.custom, (Custom{as_shot.temperature(), 12.0f}));

    change(*photo, param::tint, 30.0f, Actor::Ai);
    ASSERT_TRUE(temperature.commit());
    EXPECT_EQ(photo->state()->white_balance.custom, (Custom{4000.0f, 30.0f}));
    ASSERT_TRUE(tint.commit());
    EXPECT_EQ(photo->state()->white_balance.custom, (Custom{4000.0f, 12.0f}));
}

TEST(EditSession, AsShotAndNumbersReplaceEachOther)
{
    const auto photo = document();
    core::EditSession session = photo->begin(param::white_balance_mode, Actor::User);
    ASSERT_TRUE(session.set(param::temperature, 4000.0f));
    ASSERT_TRUE(session.set(param::tint, 12.0f));
    ASSERT_TRUE(session.set(param::white_balance_mode, "as_shot"));
    EXPECT_EQ(session.patch(), (model::EditPatch{{{param::white_balance_mode, "as_shot"}}}));
    EXPECT_FALSE(session.preview()->white_balance.custom);

    ASSERT_TRUE(session.set(param::tint, 12.0f));
    EXPECT_EQ(session.patch(), (model::EditPatch{{{param::tint, 12.0f}}}));
    ASSERT_TRUE(session.commit());
    EXPECT_EQ(photo->state()->white_balance.custom->tint, 12.0f);

    core::EditSession back = photo->begin(param::white_balance_mode, Actor::User);
    ASSERT_TRUE(back.set(param::white_balance_mode, "as_shot"));
    ASSERT_TRUE(back.commit());
    EXPECT_FALSE(photo->state()->white_balance.custom);
}

TEST(EditSession, UserDragsExposureWhileTheAiChangesWhiteBalance)
{
    const auto photo = document();
    core::EditSession drag = photo->begin(param::exposure, Actor::User);
    ASSERT_TRUE(drag.set(param::exposure, 0.5f));
    ASSERT_TRUE(photo->apply({{{param::temperature, 4000.0f}, {param::tint, 5.0f}}}, Operation::WhiteBalancePoint, Actor::Ai));
    ASSERT_TRUE(drag.set(param::exposure, 0.7f));
    ASSERT_TRUE(drag.commit());

    EXPECT_EQ(photo->state()->tone.exposure, 0.7f);
    EXPECT_EQ(photo->state()->white_balance.custom, (Custom{4000.0f, 5.0f}));
    const auto & entries = photo->history().entries();
    ASSERT_EQ(entries.size(), 3u);
    EXPECT_EQ(entries[1].actor, Actor::Ai);
    EXPECT_EQ(entries[1].state->tone.exposure, 0.0f);
    EXPECT_EQ(entries[2].actor, Actor::User);
}

TEST(EditSession, LastCommitOfTheSameSettingWins)
{
    const auto photo = document();
    core::EditSession user = photo->begin(param::exposure, Actor::User);
    core::EditSession ai = photo->begin(param::exposure, Actor::Ai);
    ASSERT_TRUE(user.set(param::exposure, 0.5f));
    ASSERT_TRUE(ai.set(param::exposure, 1.5f));
    ASSERT_TRUE(ai.commit());
    ASSERT_TRUE(user.commit());
    EXPECT_EQ(photo->state()->tone.exposure, 0.5f);
    EXPECT_EQ(exposures(*photo), (std::vector<float>{0.0f, 1.5f, 0.5f}));
    EXPECT_EQ(photo->history().entries()[1].actor, Actor::Ai);
    EXPECT_EQ(photo->history().entries()[2].actor, Actor::User);
}

TEST(EditSession, UndoByOneWhileTheOtherHasAnOpenSession)
{
    const auto photo = document();
    change(*photo, param::shadows, 20.0f, Actor::Ai);
    core::EditSession drag = photo->begin(param::exposure, Actor::User);
    ASSERT_TRUE(drag.set(param::exposure, 0.5f));
    EXPECT_EQ(drag.preview()->tone.shadows, 20.0f);

    EXPECT_TRUE(photo->undo());
    EXPECT_TRUE(drag.isOpen());
    EXPECT_EQ(drag.preview()->tone.shadows, 0.0f);
    EXPECT_EQ(drag.preview()->tone.exposure, 0.5f);

    ASSERT_TRUE(drag.commit());
    EXPECT_EQ(photo->state()->tone.shadows, 0.0f);
    EXPECT_EQ(photo->state()->tone.exposure, 0.5f);
    EXPECT_EQ(photo->history().entries().size(), 2u);
    EXPECT_FALSE(photo->redo());
}

TEST(EditSession, PreviewFollowsTheCurrentStateAndIsKeptWhenNothingChanges)
{
    const auto photo = document();
    core::EditSession session = photo->begin(param::exposure, Actor::User);
    EXPECT_EQ(session.preview(), photo->state());
    ASSERT_TRUE(session.set(param::exposure, 0.5f));
    const auto first = session.preview();
    EXPECT_EQ(first->tone.exposure, 0.5f);
    EXPECT_EQ(session.preview(), first);
    ASSERT_TRUE(session.set(param::exposure, 0.5f));
    EXPECT_EQ(session.preview(), first);

    change(*photo, param::shadows, 20.0f);
    const auto second = session.preview();
    EXPECT_EQ(second->tone.shadows, 20.0f);
    EXPECT_EQ(second->tone.exposure, 0.5f);
    EXPECT_EQ(first->tone.shadows, 0.0f);
    ASSERT_TRUE(photo->goTo(0));
    EXPECT_EQ(*session.preview(), *first);
    ASSERT_TRUE(session.commit());
    EXPECT_EQ(*photo->state(), *first);
}
