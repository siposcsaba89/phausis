#include "test_support.h"

using Custom = model::WhiteBalance::Custom;

TEST(Document, StartsWithTheUneditedState)
{
    const auto photo = document();
    ASSERT_EQ(photo->history().entries().size(), 1u);
    model::EditState expected;
    expected.profile = STANDARD.id;
    EXPECT_EQ(*photo->state(), expected);
    EXPECT_EQ(photo->history().current().actor, Actor::Program);
}

TEST(Document, NeedsACompleteProfile)
{
    model::PhotoInfo info = photoInfo();
    info.own_profiles[0].T_ColorMatrices.pop_back();
    EXPECT_EQ(core::Document::create({"a.CR2"}, info, store()).error().code, ErrorCode::Unsupported);
    info.own_profiles.clear();
    EXPECT_EQ(core::Document::create({"a.CR2"}, info, store()).error().code, ErrorCode::Unsupported);
}

TEST(Document, UndoToTheStartAndRedo)
{
    const auto photo = document();
    const auto original = photo->state();
    change(*photo, param::exposure, 1.0f);
    change(*photo, param::exposure, 2.0f);
    const auto last = photo->state();
    EXPECT_TRUE(photo->undo());
    EXPECT_TRUE(photo->undo());
    EXPECT_FALSE(photo->undo());
    EXPECT_EQ(photo->state(), original);
    EXPECT_TRUE(photo->redo());
    EXPECT_TRUE(photo->redo());
    EXPECT_FALSE(photo->redo());
    EXPECT_EQ(photo->state(), last);
}

TEST(Document, NewEditAfterUndoRemovesTheUndoneEntries)
{
    const auto photo = document();
    for (float exposure : {1.0f, 2.0f, 3.0f})
        change(*photo, param::exposure, exposure);
    ASSERT_TRUE(photo->goTo(1));
    change(*photo, param::exposure, 5.0f);
    EXPECT_EQ(exposures(*photo), (std::vector<float>{0.0f, 1.0f, 5.0f}));
}

TEST(Document, HistoryLimitKeepsTheOriginal)
{
    const auto photo = document();
    for (int i = 1; i <= 150; ++i)
        change(*photo, param::shadows, i * 0.5f);
    const auto & entries = photo->history().entries();
    ASSERT_EQ(entries.size(), 101u);
    EXPECT_EQ(entries[0].state->tone.shadows, 0.0f);
    EXPECT_EQ(entries[0].label, "Original");
    EXPECT_EQ(entries[1].state->tone.shadows, 25.5f);
    int steps = 0;
    while (photo->undo())
        ++steps;
    EXPECT_EQ(steps, 100);
    EXPECT_EQ(photo->state()->tone.shadows, 0.0f);
}

TEST(Document, RevisionGrowsWithEveryChangeOfTheCurrentState)
{
    const auto photo = document();
    EXPECT_EQ(photo->revision(), 1u);
    change(*photo, param::exposure, 1.0f);
    EXPECT_EQ(photo->revision(), 2u);
    change(*photo, param::exposure, 1.0f);
    EXPECT_EQ(photo->revision(), 2u);
    photo->undo();
    EXPECT_EQ(photo->revision(), 3u);
    photo->undo();
    EXPECT_EQ(photo->revision(), 3u);
    photo->redo();
    EXPECT_EQ(photo->revision(), 4u);
    photo->redo();
    EXPECT_EQ(photo->revision(), 4u);
    EXPECT_TRUE(photo->goTo(1));
    EXPECT_FALSE(photo->goTo(7));
    EXPECT_EQ(photo->revision(), 4u);
    EXPECT_TRUE(photo->goTo(0));
    EXPECT_EQ(photo->revision(), 5u);
}

TEST(Document, EntryKeepsLabelActorAndGroup)
{
    const auto photo = document();
    const core::GroupId group = core::randomGroupId();
    ASSERT_TRUE(photo->apply({{{param::exposure, 1.0f}}}, Operation::CopySettings, Actor::Ai, group));
    core::EditSession session = photo->begin(param::shadows, Actor::User, group);
    ASSERT_TRUE(session.set(param::shadows, 10.0f));
    ASSERT_TRUE(session.commit());
    change(*photo, param::exposure, 2.0f);
    const auto & entries = photo->history().entries();
    EXPECT_EQ(entries[1].label, "Copy settings");
    EXPECT_EQ(entries[1].actor, Actor::Ai);
    EXPECT_EQ(entries[1].group, group);
    EXPECT_EQ(entries[2].group, group);
    EXPECT_EQ(entries[3].group, core::GroupId::None);
}

TEST(Document, RejectedPatchChangesNothing)
{
    const auto photo = document();
    const auto rejected = [&](const model::EditPatch & patch) {
        return photo->apply(patch, Operation::SetSeveral, Actor::Ai).error().code;
    };
    EXPECT_EQ(rejected({{{param::exposure, 1.0f}, {param::shadows, 500.0f}}}), ErrorCode::InvalidValue);
    EXPECT_EQ(rejected({{{param::white_balance_mode, "as_shot"}, {param::tint, 5.0f}}}), ErrorCode::InvalidValue);
    EXPECT_EQ(rejected({{{param::exposure, 1.0f}, {param::profile, "Unknown@1"}}}), ErrorCode::ProfileMissing);
    EXPECT_EQ(photo->history().entries().size(), 1u);
    EXPECT_EQ(photo->state()->tone.exposure, 0.0f);
}

TEST(Document, ProfileChangeKeepsTheWhiteBalance)
{
    const auto photo = document();
    change(*photo, param::profile, "Neutral look@1");
    EXPECT_EQ(photo->state()->profile, NEUTRAL.id);
    EXPECT_FALSE(photo->state()->white_balance.custom);
    ASSERT_TRUE(photo->apply({{{param::temperature, 4000.0f}, {param::tint, 5.0f}}}, Operation::WhiteBalancePoint, Actor::User));
    change(*photo, param::profile, "Standard look@1");
    EXPECT_EQ(photo->state()->white_balance.custom, (Custom{4000.0f, 5.0f}));
}

TEST(Document, HalfSetWhiteBalanceUsesTheProfileOfTheSamePatch)
{
    auto profiles = std::make_shared<FakeStore>();
    profiles->add(STANDARD).add(NEUTRAL, cameraProfile({0.6f, 1.0f, 0.6f}));
    const auto photo = document(photoInfo(), profiles);
    model::EditState neutral = *photo->state();
    const float standard_tint = photo->profiles().whiteBalance(neutral).tint();
    neutral.profile = NEUTRAL.id;
    const float neutral_tint = photo->profiles().whiteBalance(neutral).tint();
    ASSERT_NE(standard_tint, neutral_tint);
    ASSERT_TRUE(photo->apply({{{param::profile, "Neutral look@1"}, {param::temperature, 4000.0f}}}, Operation::SetSeveral, Actor::Ai));
    EXPECT_EQ(photo->state()->white_balance.custom, (Custom{4000.0f, neutral_tint}));
}

TEST(Document, ProfileListChangesBeforeTheFirstCommit)
{
    const auto photo = document(photoInfo(), store({}));
    EXPECT_EQ(photo->state()->profile, core::APPROXIMATE_PROFILE);
    core::EditSession session = photo->begin(param::exposure, Actor::User);
    ASSERT_TRUE(session.set(param::exposure, 0.5f));

    photo->setProfileStore(store());
    EXPECT_EQ(photo->state()->profile, STANDARD.id);
    EXPECT_EQ(photo->revision(), 2u);
    EXPECT_EQ(photo->history().entries().size(), 1u);
    EXPECT_EQ(session.preview()->profile, STANDARD.id);
    EXPECT_EQ(session.preview()->tone.exposure, 0.5f);

    photo->setProfileStore(store());
    EXPECT_EQ(photo->revision(), 2u);
}

TEST(Document, ProfileListChangesAfterTheFirstCommit)
{
    const auto photo = document(photoInfo(), store({}));
    const color::ProfileId approximate = photo->state()->profile;
    change(*photo, param::exposure, 0.5f);
    photo->setProfileStore(store());
    EXPECT_EQ(photo->state()->profile, approximate);
    photo->undo();
    EXPECT_EQ(photo->state()->profile, approximate);
    photo->setProfileStore(store({NEUTRAL}));
    EXPECT_EQ(photo->state()->profile, approximate);
    change(*photo, param::profile, "Neutral look@1");
    EXPECT_EQ(photo->state()->profile, NEUTRAL.id);
}

TEST(Document, UnchangedCommitDoesNotFreezeTheOriginal)
{
    const auto photo = document(photoInfo(), store({}));
    change(*photo, param::exposure, 0.0f);
    photo->setProfileStore(store());
    EXPECT_EQ(photo->state()->profile, STANDARD.id);
}

TEST(Document, RemovedProfileKeepsItsNameAndRendersWithTheDefault)
{
    const auto photo = document();
    change(*photo, param::profile, "Neutral look@1");
    photo->setProfileStore(store({STANDARD}));
    EXPECT_EQ(photo->state()->profile, NEUTRAL.id);
    EXPECT_EQ(photo->profiles().find(photo->state()->profile).error().code, ErrorCode::ProfileMissing);
    EXPECT_EQ(photo->renderRequest(photo->state()).profile, photo->profiles().find(STANDARD.id).value());
}

TEST(Document, RendererGetsTheFinalProfileAndNumbers)
{
    const auto photo = document();
    FakeRenderer renderer;
    int finished = 0;
    const auto render = [&](std::shared_ptr<const model::EditState> state) {
        renderer.render(photo->renderRequest(std::move(state)), [&](const auto & result) { finished += bool(result); });
    };
    render(photo->state());
    core::EditSession session = photo->begin(param::white_balance_mode, Actor::User);
    ASSERT_TRUE(session.set(param::temperature, 4000.0f));
    ASSERT_TRUE(session.set(param::tint, 5.0f));
    render(session.preview());

    EXPECT_EQ(finished, 2);
    ASSERT_EQ(renderer.requests.size(), 2u);
    const auto & [as_shot, custom] = std::tie(renderer.requests[0], renderer.requests[1]);
    EXPECT_EQ(as_shot.photo, photo->photo());
    EXPECT_EQ(as_shot.state, photo->state());
    const auto expected = color::asShotWhiteBalance(photo->info().as_shot_neutral, *as_shot.profile);
    EXPECT_EQ(as_shot.white_balance.temperature(), expected.temperature());
    EXPECT_EQ(as_shot.white_balance.tint(), expected.tint());
    EXPECT_EQ(custom.state, session.preview());
    EXPECT_EQ(custom.white_balance.temperature(), 4000.0f);
    EXPECT_EQ(custom.white_balance.tint(), 5.0f);
    EXPECT_EQ(custom.profile, as_shot.profile);
}

TEST(Document, ListenerIsToldWhatChanged)
{
    using core::DocumentChange;
    const auto photo = document();
    std::vector<DocumentChange> changes;
    photo->setListener([&](DocumentChange change) { changes.push_back(change); });
    change(*photo, param::exposure, 1.0f);
    change(*photo, param::exposure, 1.0f);
    photo->undo();
    photo->undo();
    photo->redo();
    EXPECT_TRUE(photo->goTo(1));
    EXPECT_TRUE(photo->goTo(0));
    EXPECT_EQ(changes, std::vector(4, DocumentChange::Edit));

    changes.clear();
    photo->setProfileStore(store());
    EXPECT_TRUE(changes.empty());
    auto other = std::make_shared<FakeStore>();
    other->add(STANDARD, cameraProfile({0.6f, 1.0f, 0.6f}));
    photo->setProfileStore(other);
    EXPECT_EQ(changes, std::vector{DocumentChange::Image});
}

TEST(Document, OpenSessionIsDrawnAgainAfterEveryNewProfileList)
{
    const auto photo = document();
    int changes = 0;
    photo->setListener([&](core::DocumentChange) { ++changes; });
    core::EditSession session = photo->begin(param::profile, Actor::User);
    ASSERT_TRUE(session.set(param::profile, "Neutral look@1"));
    photo->setProfileStore(store({STANDARD}));
    EXPECT_EQ(changes, 1);
}

TEST(Document, ReadOnlyEditsCannotBeChanged)
{
    const auto photo = document();
    change(*photo, param::exposure, 1.0f);
    change(*photo, param::exposure, 2.0f);
    photo->undo();
    core::EditSession session = photo->begin(param::exposure, Actor::User);
    ASSERT_TRUE(session.set(param::exposure, 3.0f));
    photo->setReadOnly(true);
    EXPECT_EQ(photo->apply({{{param::exposure, 3.0f}}}, param::exposure, Actor::User).error().code, ErrorCode::ReadOnly);
    EXPECT_EQ(photo->goTo(0).error().code, ErrorCode::ReadOnly);
    EXPECT_FALSE(photo->undo());
    EXPECT_FALSE(photo->redo());
    EXPECT_EQ(session.commit().error().code, ErrorCode::ReadOnly);
    EXPECT_FALSE(session.isOpen());
    EXPECT_EQ(photo->state()->tone.exposure, 1.0f);
}

TEST(Document, ContinuesARestoredHistory)
{
    const auto before = document();
    change(*before, param::exposure, 1.0f);
    change(*before, param::exposure, 2.0f);
    std::vector<core::HistoryEntry> entries = before->history().entries();
    entries[1].unknown_state_fields = R"({"masks":1})";
    const auto photo = core::Document::create(before->photo(), photoInfo(), store(), core::History(entries, 1), 50)
        .value();
    EXPECT_EQ(photo->state()->tone.exposure, 1.0f);
    EXPECT_EQ(photo->revision(), 50u);
    EXPECT_FALSE(photo->isSameImage(49));
    change(*photo, param::shadows, 7.0f);
    EXPECT_TRUE(photo->isSameImage(50));
    EXPECT_TRUE(photo->isSameImage(51));
    EXPECT_FALSE(photo->isSameImage(52));
    EXPECT_EQ(exposures(*photo), (std::vector<float>{0.0f, 1.0f, 1.0f}));
    EXPECT_EQ(photo->history().current().unknown_state_fields, entries[1].unknown_state_fields);
}

TEST(Document, MeasuredValuesCanBeOutsideTheRanges)
{
    const auto photo = document();
    const model::EditPatch patch{{{param::temperature, 60000.0f}, {param::tint, 150.0f}}};
    EXPECT_EQ(photo->apply(patch, Operation::WhiteBalancePoint, Actor::User).error().code, ErrorCode::InvalidValue);
    EXPECT_TRUE(photo->applyMeasured(patch, Operation::WhiteBalancePoint, Actor::User));
    EXPECT_EQ(photo->state()->white_balance.custom, (Custom{60000.0f, 150.0f}));
}

TEST(Document, PositionsAreValidUntilTheGeometryChanges)
{
    const auto photo = document();
    const uint64_t first = photo->revision();
    change(*photo, param::exposure, 1.0f);
    EXPECT_TRUE(photo->isSameImage(first));
    for (const auto & [id, value] : model::EditPatch{{{param::crop, color::Crop{0.0f, 0.0f, 0.5f, 0.5f}}, {param::angle, 3.0f},
             {param::turn, "90"}}}.values)
    {
        const uint64_t before = photo->revision();
        change(*photo, id, value);
        EXPECT_FALSE(photo->isSameImage(before));
        EXPECT_TRUE(photo->isSameImage(photo->revision()));
    }
    const uint64_t turned = photo->revision();
    photo->undo();
    EXPECT_FALSE(photo->isSameImage(turned));
}
