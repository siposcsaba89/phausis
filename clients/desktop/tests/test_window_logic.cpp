#include <atomic>
#include <set>
#include <memory>
#include <random>
#include <thread>
#include <gtest/gtest.h>
#include <logic/draw_reasons.h>
#include <logic/key_commands.h>
#include <logic/newest.h>
#include <logic/picture_requests.h>
#include <logic/view.h>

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

TEST(Keys, AltGrWritesCharacters)
{
    for (const uint32_t key : {'z', 'y', 'o', '0', '1'})
        EXPECT_EQ(keyCommand({.key = key, .control = true, .alt = true}, true), KeyCommand::None);
}

TEST(Keys, LettersBelongToTheTextField)
{
    EXPECT_EQ(keyCommand({.key = 'z'}, false), KeyCommand::ToggleZoom);
    EXPECT_EQ(keyCommand({.key = 'z'}, true), KeyCommand::None);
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

TEST(NewestResult, ForgetsAnEarlierPhoto)
{
    Newest<int> results;
    results.put(1, 10);
    results.forget(4);
    EXPECT_FALSE(results.take());
    EXPECT_FALSE(results.put(4, 40));
    EXPECT_TRUE(results.put(5, 50));
}

TEST(NewestResult, NeverGoesBackWithManyThreads)
{
    Newest<std::shared_ptr<uint64_t>> results;
    std::atomic<uint64_t> next = 0;
    std::atomic<int> running = 4;
    std::vector<std::jthread> threads;
    for (int i = 0; i < 4; ++i)
        threads.emplace_back([&] {
            for (int k = 0; k < 20000; ++k)
            {
                const uint64_t number = ++next;
                results.put(number, std::make_shared<uint64_t>(number));
            }
            --running;
        });
    uint64_t last = 0;
    while (running > 0 || results.isWaiting())
        if (const auto result = results.take())
        {
            EXPECT_GT(**result, last);
            last = **result;
        }
    EXPECT_EQ(last, 80000u);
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

TEST(Reasons, HaveDifferentNames)
{
    std::set<std::string_view> names;
    for (size_t i = 0; i < size_t(DrawReason::Count); ++i)
        names.insert(nameOf(DrawReason(i)));
    EXPECT_EQ(names.size(), size_t(DrawReason::Count));
    EXPECT_FALSE(names.contains("unknown"));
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

TEST(Requests, OnlyCopiedPicturesAreSmallerWhileSomethingMoves)
{
    const model::Size large{3000, 2000};
    EXPECT_EQ(pictureSize(large, false, true), large);
    EXPECT_EQ(pictureSize(large, true, false), large);
    EXPECT_EQ(pictureSize({900, 600}, true, true), (model::Size{900, 600}));
    const model::Size small = pictureSize(large, true, true);
    EXPECT_LE(small.width * small.height, 1'000'000);
    EXPECT_NEAR(float(small.width) / small.height, 1.5f, 0.01f);
}

namespace
{
View viewOf(model::Size photo = {6000, 4000}, model::Size canvas = {1200, 700})
{
    View view;
    view.setCanvas(canvas);
    view.setPhoto(photo);
    return view;
}

void finish(View & view)
{
    for (int i = 0; view.isMoving() && i < 1000; ++i)
        view.animate(16.0);
    EXPECT_FALSE(view.isMoving());
}
}

TEST(ViewTest, FitsTheWholePhotoInTheMiddle)
{
    const View view = viewOf();
    EXPECT_TRUE(view.isFit());
    EXPECT_EQ(view.region(), model::Rect());
    EXPECT_EQ(view.size(), (model::Size{1050, 700}));
    EXPECT_EQ(view.place(view.region()), (PixelRect{75, 0, 1050, 700}));
}

TEST(ViewTest, NeverEnlargesASmallPhotoToFit)
{
    const View view = viewOf({300, 200});
    EXPECT_EQ(view.size(), (model::Size{300, 200}));
    EXPECT_EQ(view.place(view.region()), (PixelRect{450, 250, 300, 200}));
}

TEST(ViewTest, ShowsWholePixelsAtFullSize)
{
    View view = viewOf();
    view.zoomTo(1.0, {600, 350});
    finish(view);
    EXPECT_EQ(view.zoom(), 1.0);
    EXPECT_EQ(view.size(), (model::Size{1200, 700}));
    EXPECT_FLOAT_EQ(view.region().x * 6000.0f, 2400.0f);
    EXPECT_FLOAT_EQ(view.region().y * 4000.0f, 1650.0f);
    const PixelRect place = view.place(view.region());
    EXPECT_NEAR(place.x, 0.0f, 1e-2f);
    EXPECT_NEAR(place.width, 1200.0f, 1e-2f);
}

TEST(ViewTest, KeepsThePointUnderThePointer)
{
    View view = viewOf();
    const model::Point anchor{400, 300};
    const auto under = [&] {
        const PixelRect whole = view.place({});
        return model::Point{(anchor.x - whole.x) / whole.width, (anchor.y - whole.y) / whole.height};
    };
    const model::Point before = under();
    view.zoomTo(1.0, anchor);
    finish(view);
    EXPECT_NEAR(under().x, before.x, 0.001f);
    EXPECT_NEAR(under().y, before.y, 0.001f);
}

TEST(ViewTest, StopsAtTheEdgesOfThePhoto)
{
    View view = viewOf();
    view.zoomTo(1.0, {600, 350});
    finish(view);
    view.pan(1.0e6f, 1.0e6f);
    EXPECT_EQ(view.region().x, 0.0f);
    EXPECT_EQ(view.region().y, 0.0f);
    view.pan(-1.0e6f, -1.0e6f);
    EXPECT_FLOAT_EQ(view.region().x + view.region().width, 1.0f);
    EXPECT_FLOAT_EQ(view.region().y + view.region().height, 1.0f);
}

TEST(ViewTest, ReturnsToFit)
{
    View view = viewOf();
    view.zoomBy(3.0, {100, 100});
    finish(view);
    EXPECT_FALSE(view.isFit());
    view.zoomBy(0.01, {100, 100});
    finish(view);
    EXPECT_TRUE(view.isFit());
    EXPECT_EQ(view.region(), model::Rect());
}

TEST(ViewTest, SurvivesAnyCanvas)
{
    View view = viewOf();
    view.zoomTo(1.0, {0, 0});
    for (const model::Size canvas : {model::Size{0, 0}, {1, 1}, {7000, 5000}, {20, 3000}, {1200, 700}})
    {
        view.setCanvas(canvas);
        view.animate(16.0);
        EXPECT_GE(view.size().width, 1);
        EXPECT_GE(view.size().height, 1);
        EXPECT_GE(view.region().x, 0.0f);
        EXPECT_LE(view.region().x + view.region().width, 1.0001f);
    }
}
