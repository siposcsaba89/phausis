#include <memory>
#include <gtest/gtest.h>
#include <logic/compare_line.h>
#include <logic/draw_reasons.h>
#include <logic/key_commands.h>
#include <logic/newest.h>
#include <logic/picture_requests.h>

using namespace desktop;

TEST(Keys, UndoAndRedo)
{
    for (const bool typing : {false, true})
    {
        EXPECT_EQ(keyCommand({.key = 'z', .control = true}, typing), KeyCommand::Undo);
        EXPECT_EQ(keyCommand({.key = 'y', .control = true}, typing), KeyCommand::Redo);
        EXPECT_EQ(keyCommand({.key = 'z', .control = true, .shift = true}, typing), KeyCommand::Redo);
        EXPECT_EQ(keyCommand({.key = KeyPress::Escape}, typing), KeyCommand::Cancel);
    }
}

TEST(Keys, ComparingNeedsShift)
{
    EXPECT_EQ(keyCommand({.key = 'y'}, false), KeyCommand::ShowBefore);
    EXPECT_EQ(keyCommand({.key = 'y', .shift = true}, false), KeyCommand::Compare);
    EXPECT_EQ(keyCommand({.key = 'y', .shift = true}, true), KeyCommand::None);
}

TEST(CompareLine, StaysOnTheVisiblePartOfThePhoto)
{
    CompareLine line;
    line.setRoom(visiblePart({100.0f, 0.0f, 400.0f, 300.0f}, {900, 300}), 20.0f);
    EXPECT_EQ(line.position(), 300.0f);
    EXPECT_FALSE(line.move(350.0f)) << "nobody holds it";
    line.press(304.0f);
    EXPECT_FALSE(line.move(304.0f)) << "it does not jump to the pointer";
    EXPECT_TRUE(line.move(204.0f));
    EXPECT_EQ(line.position(), 200.0f);
    line.move(-1000.0f);
    EXPECT_EQ(line.position(), 120.0f);
    line.move(1000.0f);
    EXPECT_EQ(line.position(), 480.0f);
    line.release();
    line.setRoom(visiblePart({-3000.0f, -50.0f, 8000.0f, 5000.0f}, {900, 300}), 20.0f);
    EXPECT_EQ(line.room(), (PixelRect{0.0f, 0.0f, 900.0f, 300.0f}));
    EXPECT_EQ(line.position(), 855.0f) << "the same share of what is visible";
    line.setRoom({10.0f, 0.0f, 30.0f, 300.0f}, 20.0f);
    EXPECT_EQ(line.position(), 25.0f);
    line.centre();
    EXPECT_EQ(line.position(), 25.0f);
}

TEST(NewestResult, DropsWhatComesTooLate)
{
    Newest<int> results;
    EXPECT_FALSE(results.take());
    EXPECT_TRUE(results.put(2, 20));
    EXPECT_FALSE(results.put(1, 10));
    EXPECT_TRUE(results.isWaiting());
    EXPECT_EQ(results.take(), 20);
    EXPECT_FALSE(results.put(2, 21));
    EXPECT_FALSE(results.put(1, 10));
    EXPECT_TRUE(results.put(3, 30));
    EXPECT_TRUE(results.put(5, 50));
    EXPECT_EQ(results.take(), 50);
}

TEST(Reasons, NoReasonMeansNoFrame)
{
    DrawReasons reasons;
    EXPECT_FALSE(reasons.any());
    reasons.add(DrawReason::Edit);
    reasons.add(DrawReason::Edit);
    reasons.add(DrawReason::Pointer);
    EXPECT_TRUE(reasons.any());
    EXPECT_EQ(reasons.take(), "pointer, edit");
    EXPECT_FALSE(reasons.any());
    EXPECT_EQ(reasons.take(), "");
    EXPECT_EQ(reasons.count(DrawReason::Edit), 1);
}

namespace
{
model::RenderRequest request(float exposure = 0.0f)
{
    model::RenderRequest result;
    model::EditState state;
    state.tone.exposure = exposure;
    result.state = std::make_shared<const model::EditState>(state);
    result.output_size = {900, 600};
    return result;
}
}

TEST(Requests, OnlyForAnotherPicture)
{
    PictureRequests requests;
    EXPECT_EQ(requests.next(1, request()), 1u);
    EXPECT_FALSE(requests.next(1, request()));
    EXPECT_EQ(requests.next(1, request(1.0f)), 2u);
    EXPECT_EQ(requests.next(2, request(1.0f)), 3u);
    auto other = request(1.0f);
    other.region = {0.25f, 0.25f, 0.5f, 0.5f};
    EXPECT_EQ(requests.next(2, other), 4u);
    other.output_size = {901, 600};
    EXPECT_EQ(requests.next(2, other), 5u);
    other.white_balance = {5000.0f, 3.0f};
    EXPECT_EQ(requests.next(2, other), 6u);
    EXPECT_FALSE(requests.next(2, other));
    EXPECT_EQ(requests.last(), 6u);
}
