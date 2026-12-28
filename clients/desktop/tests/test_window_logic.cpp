#include <limits>
#include <memory>
#include <gtest/gtest.h>
#include <logic/key_table.h>
#include <logic/compare_line.h>
#include <logic/memory_relief.h>
#include <logic/moving_size.h>
#include <logic/newest.h>
#include <logic/picture_requests.h>

using namespace desktop;

namespace
{
std::string_view actionFor(const KeyPress & press, Scope scope, bool typing = false)
{
    const std::optional<Action> action = KeyTable().find(press, scope, typing);
    return action ? action->info().name : std::string_view();
}
}

TEST(Keys, WithoutCtrlBelongToTheTextFieldWhileTyping)
{
    for (const bool typing : {false, true})
    {
        EXPECT_EQ(actionFor({.key = 'z', .control = true}, Scope::Gallery, typing), "undo");
        EXPECT_EQ(actionFor({.key = 'y', .control = true}, Scope::Editor, typing), "redo");
        EXPECT_EQ(actionFor({.key = 'z', .control = true, .shift = true}, Scope::Editor, typing), "redo");
        EXPECT_EQ(actionFor({.key = KeyPress::Escape, .alt = true}, Scope::Editor, typing), "cancel");
        EXPECT_EQ(actionFor({.key = 'e', .control = true, .alt = true}, Scope::Editor, typing), "") << "AltGr writes a character";
        EXPECT_EQ(actionFor({.key = 'g'}, Scope::Editor, typing), typing ? "" : "show_gallery");
        EXPECT_EQ(actionFor({.key = '5'}, Scope::Gallery, typing), typing ? "" : "rate_5");
        EXPECT_EQ(actionFor({.key = 'v', .control = true}, Scope::Gallery, typing), typing ? "" : "paste_settings");
        EXPECT_EQ(actionFor({.key = KeyPress::Delete}, Scope::Gallery, typing), typing ? "" : "recycle");
        EXPECT_EQ(actionFor({.key = KeyPress::Down, .shift = true}, Scope::Gallery, typing), typing ? "" : "select_down");
        EXPECT_EQ(actionFor({.key = 'y', .shift = true}, Scope::Editor, typing), typing ? "" : "compare");
    }
}

TEST(Keys, DependOnShiftAndOnThePlace)
{
    EXPECT_EQ(actionFor({.key = 'y'}, Scope::Editor), "show_before");
    EXPECT_EQ(actionFor({.key = '\\'}, Scope::Editor), "show_before");
    EXPECT_EQ(actionFor({.key = KeyPress::F10, .shift = true}, Scope::Editor), "menu");
    EXPECT_EQ(actionFor({.key = KeyPress::Delete, .shift = true}, Scope::Gallery), "");
    EXPECT_EQ(actionFor({.key = 'v', .control = true, .shift = true}, Scope::Gallery), "choose_settings");
    EXPECT_EQ(actionFor({.key = KeyPress::Left}, Scope::Gallery), "go_left");
    EXPECT_EQ(actionFor({.key = KeyPress::Left}, Scope::Editor), "previous");
    EXPECT_EQ(actionFor({.key = KeyPress::Up}, Scope::Editor), "");
}

TEST(Keys, NoTwoActionsShareOne)
{
    for (const ActionInfo & info : ACTIONS)
        for (const Key & key : {info.key, info.other_key})
            for (const Scope scope : {Scope::Gallery, Scope::Editor})
            {
                const bool shift = key.with == With::Shift || key.with == With::ControlShift;
                const bool control = key.with == With::Control || key.with == With::ControlShift || key.with == With::ControlAnyShift;
                if (key.key != 0 && (info.scope == Scope::Everywhere || info.scope == scope))
                    EXPECT_EQ(actionFor({.key = key.key, .control = control, .shift = shift}, scope), info.name);
            }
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

namespace
{
constexpr model::Size SCREEN{1600, 1065};

/// The size of the last of some pictures of one movement.
model::Size move(desktop::MovingSize & moving, double ms_per_megapixel, int pictures, bool is_exact = true)
{
    model::Size size;
    for (int i = 0; i < pictures; ++i)
    {
        moving.setMoving(true);
        size = desktop::pictureSize(SCREEN, desktop::PictureCost::SlowChip, true, moving.mostPixels());
        model::RenderRequest picture = request(float(i));
        picture.output_size = size;
        picture.may_be_unfinished = true;
        moving.add(picture, {size.width * size.height / 1e6 * ms_per_megapixel, is_exact});
    }
    moving.setMoving(false);
    return size;
}
}

TEST(MovingSize, FastDevicesKeepTheirSize)
{
    desktop::MovingSize moving;
    EXPECT_EQ(move(moving, 8.0, 20), SCREEN);
    move(moving, 80.0, 2);
    EXPECT_EQ(move(moving, 8.0, 20), SCREEN) << "after a short pause";
    EXPECT_EQ(move(moving, 80.0, 20, false), SCREEN) << "while something else is calculated";
    for (const float sharpening : {10.0f, 20.0f, 30.0f, 40.0f, 50.0f})
    {
        model::RenderRequest picture = request();
        model::EditState state = *picture.state;
        state.detail.sharpening = sharpening;
        picture.state = std::make_shared<const model::EditState>(state);
        picture.may_be_unfinished = true;
        moving.add(picture, {100.0, true});
    }
    EXPECT_EQ(moving.mostPixels(), std::numeric_limits<double>::infinity()) << "while the photo is sharpened for each picture";
}

TEST(MovingSize, SlowDevicesGetASmallerOneThatStays)
{
    desktop::MovingSize moving;
    const model::Size size = move(moving, 82.0, 10);
    EXPECT_NEAR(size.width * size.height / 1e6 * 82.0, 33.0, 1.0);
    EXPECT_EQ(move(moving, 82.0, 50), size);
    EXPECT_EQ(move(moving, 60.0, 50), size) << "a little faster";
    EXPECT_EQ(move(moving, 95.0, 50), size) << "a little slower";
    EXPECT_EQ(desktop::pictureSize(SCREEN, desktop::PictureCost::SlowChip, false, moving.mostPixels()), SCREEN);

    EXPECT_EQ(move(moving, 8.0, 50), size) << "it does not grow while something moves";
    EXPECT_EQ(move(moving, 8.0, 1), SCREEN);

    const model::Size smallest = move(moving, 1000.0, 50);
    EXPECT_NEAR(smallest.width * smallest.height, 0.3e6, 2000.0);
}

TEST(MemoryRelief, ComesInStepsAndAWarningAsksForEverything)
{
    constexpr uint64_t MB = uint64_t(1) << 20;
    EXPECT_EQ(desktop::reliefFor(900 * MB, false), desktop::MemoryRelief::None);
    EXPECT_EQ(desktop::reliefFor(500 * MB, false), desktop::MemoryRelief::Prepared);
    EXPECT_EQ(desktop::reliefFor(300 * MB, false), desktop::MemoryRelief::KeptPictures);
    EXPECT_EQ(desktop::reliefFor(200 * MB, false), desktop::MemoryRelief::KeptDetail);
    EXPECT_EQ(desktop::reliefFor(0, false), desktop::MemoryRelief::OtherPhotos);
    EXPECT_EQ(desktop::reliefFor(900 * MB, true), desktop::MemoryRelief::OtherPhotos);
}
