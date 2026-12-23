#include <memory>
#include <gtest/gtest.h>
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
    requests.repeat();
    EXPECT_EQ(requests.next(2, other), 7u);
    EXPECT_EQ(requests.last(), 7u);
}
