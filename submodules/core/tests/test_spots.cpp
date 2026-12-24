#include "workspace_support.h"
#include <core/photo_changes.h>
#include <core/spots.h>

namespace
{
constexpr float DISTANCE = WaitingRenderer::SOURCE_DISTANCE;

class Spots : public WorkspaceTest
{
protected:
    const model::Spots & spots(const model::PhotoId & photo = A)
    {
        return loaded(photo).state()->spots;
    }
    void add(model::Point centre, float radius = 0.01f, std::optional<model::Point> source = {})
    {
        Outcome outcome;
        core::addSpot(*workspace, A, loaded(A).revision(), centre, radius, source, Actor::User, outcome.done());
        settle();
        EXPECT_TRUE(outcome.succeeded());
    }
    void set(const model::EditPatch & patch)
    {
        core::apply(*workspace, A, patch, Operation::SetSeveral, Actor::User, nullptr);
        settle();
    }
    void change(size_t index, core::SpotChange change)
    {
        Outcome outcome;
        core::changeSpot(*workspace, A, loaded(A).revision(), index, change, Actor::User, outcome.done());
        settle();
        EXPECT_TRUE(outcome.succeeded());
    }
};
}

TEST_F(Spots, EachChangeIsOneStep)
{
    add({0.25f, 0.5f});
    add({0.5f, 0.25f}, 0.01f, model::Point{0.75f, 0.25f});
    EXPECT_EQ(spots(), (model::Spots{{{0.25f, 0.5f}, 0.01f, {0.25f + DISTANCE, 0.5f}}, {{0.5f, 0.25f}, 0.01f, {0.75f, 0.25f}, true}}));
    change(0, {.centre = model::Point{0.5f, 0.5f}, .radius = 0.02f});
    change(1, {.centre = model::Point{0.5f, 0.375f}});
    EXPECT_EQ(spots(), (model::Spots{{{0.5f, 0.5f}, 0.02f, {0.5f + DISTANCE, 0.5f}}, {{0.5f, 0.375f}, 0.01f, {0.75f, 0.375f}, true}}));
    change(1, {.finds_source = true});
    EXPECT_EQ(spots()[1], (model::Spot{{0.5f, 0.375f}, 0.01f, {0.5f + DISTANCE, 0.375f}}));
    Outcome removed, undone;
    core::removeSpot(*workspace, A, loaded(A).revision(), 0, Actor::User, removed.done());
    settle();
    EXPECT_EQ(spots().size(), 1u);
    core::undo(*workspace, A, undone.done());
    settle();
    EXPECT_EQ(spots().size(), 2u);
    EXPECT_EQ(loaded(A).history().position(), 5u);
}

TEST_F(Spots, NumbersAndPositionsBelongToARevision)
{
    const uint64_t empty = loaded(A).revision();
    add({0.25f, 0.5f});
    Outcome same_image, old_number, no_number, outside, too_large;
    core::addSpot(*workspace, A, empty, {0.5f, 0.5f}, 0.01f, {}, Actor::Ai, same_image.done());
    core::removeSpot(*workspace, A, empty, 0, Actor::Ai, old_number.done());
    settle();
    const uint64_t now = loaded(A).revision();
    core::removeSpot(*workspace, A, now, 2, Actor::Ai, no_number.done());
    core::addSpot(*workspace, A, now, {0.5f, 1.5f}, 0.01f, {}, Actor::Ai, outside.done());
    core::changeSpot(*workspace, A, now, 0, {.radius = 0.5f}, Actor::Ai, too_large.done());
    settle();
    EXPECT_TRUE(same_image.succeeded());
    EXPECT_EQ(old_number.error(), ErrorCode::StaleRevision);
    EXPECT_EQ(no_number.error(), ErrorCode::NotFound);
    EXPECT_EQ(outside.error(), ErrorCode::InvalidValue);
    EXPECT_EQ(too_large.error(), ErrorCode::InvalidValue);
    EXPECT_EQ(spots().size(), 2u);
}

TEST_F(Spots, PlacesInTheTurnedCropAreStoredOnTheSensor)
{
    set({{{param::crop, color::Crop{0.5f, 0.5f, 0.5f, 0.5f}}, {param::turn, "180"}}});
    add({0.5f, 0.25f});
    ASSERT_EQ(spots().size(), 1u);
    EXPECT_NEAR(spots()[0].centre.x, 0.75f, 1e-5f);
    EXPECT_NEAR(spots()[0].centre.y, 0.875f, 1e-5f);
}

TEST_F(Spots, SourceStaysInsideThePhoto)
{
    const model::Spot spot{{0.5f, 0.5f}, 0.02f, {0.6f, 0.5f}, true};
    const model::Spot moved = core::movedSpot(spot, {0.97f, -0.2f}, {6000, 4000});
    EXPECT_EQ(moved.centre, (model::Point{0.97f, 0.0f}));
    EXPECT_FLOAT_EQ(moved.source.x, 0.98f);
    EXPECT_FLOAT_EQ(moved.source.y, 0.03f);
}

TEST_F(Spots, AFinishedDragFindsTheSourceAgain)
{
    add({0.25f, 0.5f});
    (void)loaded(A);
    const auto session = std::make_shared<core::EditSession>(workspace->begin(A, Operation::ChangeSpot, Actor::User).value());
    model::Spots dragged = spots();
    dragged[0] = core::movedSpot(dragged[0], {0.5f, 0.25f}, {6000, 4000});
    dragged[0].radius = 0.02f;
    ASSERT_TRUE(session->set(param::spots, dragged));
    Outcome outcome;
    core::commitSpot(*workspace, session, 0, outcome.done());
    settle();
    EXPECT_TRUE(outcome.succeeded());
    EXPECT_EQ(spots(), (model::Spots{{{0.5f, 0.25f}, 0.02f, {0.5f + DISTANCE, 0.25f}}}));
    EXPECT_EQ(loaded(A).history().position(), 2u);
}

TEST_F(Spots, CopiesGetNewSourcesAndOtherCamerasNone)
{
    source->photos[C].metadata.model = "Canon EOS R5";
    add({0.25f, 0.5f}, 0.01f, model::Point{0.75f, 0.25f});
    Outcome same, other;
    core::copySettings(*workspace, A, B, {param::spots, param::exposure}, Actor::User, same.done());
    core::copySettings(*workspace, A, C, {param::spots}, Actor::User, other.done());
    settle();
    EXPECT_TRUE(same.succeeded());
    EXPECT_EQ(spots(B), (model::Spots{{{0.25f, 0.5f}, 0.01f, {0.25f + DISTANCE, 0.5f}}}));
    EXPECT_TRUE(spots(C).empty());
    EXPECT_EQ(other.result.value().value().skipped, std::vector{param::spots});
    EXPECT_FALSE(core::usualPresetSettings().contains(param::spots));
}

TEST_F(Spots, ThereIsALargestNumber)
{
    model::Spots many(model::Spot::MAX_COUNT, {{0.5f, 0.5f}, 0.01f, {0.6f, 0.5f}});
    set({{{param::spots, many}}});
    EXPECT_EQ(spots().size(), model::Spot::MAX_COUNT);
    Outcome one_more;
    core::addSpot(*workspace, A, loaded(A).revision(), {0.25f, 0.5f}, 0.01f, {}, Actor::User, one_more.done());
    settle();
    EXPECT_EQ(one_more.error(), ErrorCode::InvalidValue);
}
