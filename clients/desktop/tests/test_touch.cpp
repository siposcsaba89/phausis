#include <gtest/gtest.h>
#include <logic/touch_gesture.h>

using namespace desktop;
using Kind = TouchAction::Kind;

namespace
{
constexpr model::Point START{500, 500};

/// Moves in small steps, as a finger does, and gives every kind of action that came.
std::vector<Kind> drag(TouchGesture & touch, TouchTarget target, model::Point way, double & time)
{
    std::vector<Kind> kinds;
    const auto add = [&](const TouchAction & action) {
        if (action.kind != Kind::None && (kinds.empty() || kinds.back() != action.kind))
            kinds.push_back(action.kind);
    };
    touch.down(START, target, time);
    for (int i = 1; i <= 20; ++i)
        add(touch.move({START.x + way.x * i / 20, START.y + way.y * i / 20}, time += 8.0));
    add(touch.up({START.x + way.x, START.y + way.y}, time += 8.0));
    return kinds;
}

std::vector<Kind> drag(TouchTarget target, model::Point way)
{
    TouchGesture touch;
    touch.setScale(2.0f);
    double time = 1000.0;
    return drag(touch, target, way, time);
}
}

TEST(Touch, ASliderMovesOnlyWhenTheFingerGoesSideways)
{
    const std::vector<Kind> slides{Kind::Press, Kind::Move, Kind::Release};
    const std::vector<Kind> scrolls{Kind::Scroll};
    EXPECT_EQ(drag(TouchTarget::Sideways, {200, 0}), slides);
    EXPECT_EQ(drag(TouchTarget::Sideways, {-200, 80}), slides);
    EXPECT_EQ(drag(TouchTarget::Sideways, {0, 200}), scrolls);
    EXPECT_EQ(drag(TouchTarget::Sideways, {80, -200}), scrolls);
    EXPECT_EQ(drag(TouchTarget::Sideways, {200, 200}), scrolls) << "in doubt nothing is changed";
    EXPECT_EQ(drag(TouchTarget::Scroll, {0, 200}), scrolls);
    EXPECT_TRUE(drag(TouchTarget::Scroll, {200, 0}).empty()) << "it is no tap either";
    EXPECT_EQ(drag(TouchTarget::Free, {0, 200}), slides);
}

TEST(Touch, TheDecisionStays)
{
    TouchGesture touch;
    touch.down(START, TouchTarget::Sideways, 0.0);
    EXPECT_EQ(touch.move({505, 503}, 10.0).kind, Kind::None);
    EXPECT_EQ(touch.move({502, 520}, 20.0).kind, Kind::Scroll);
    EXPECT_EQ(touch.move({900, 520}, 30.0).kind, Kind::Scroll);
    EXPECT_EQ(touch.up({900, 520}, 500.0).kind, Kind::None);

    touch.down(START, TouchTarget::Sideways, 1000.0);
    const TouchAction press = touch.move({520, 502}, 1010.0);
    EXPECT_EQ(press.kind, Kind::Press);
    EXPECT_EQ(press.start.x, START.x);
    EXPECT_EQ(press.point.x, 520);
    EXPECT_EQ(touch.move({520, 900}, 1020.0).kind, Kind::Move);
    EXPECT_EQ(touch.cancel().kind, Kind::Release);
    EXPECT_EQ(touch.up({520, 900}, 1030.0).kind, Kind::None);
}

TEST(Touch, ADoubleTapMayMissBySomeMillimetres)
{
    TouchGesture touch;
    touch.setScale(2.0f);
    const auto tap = [&](model::Point point, double time) {
        touch.down(point, TouchTarget::Scroll, time);
        return touch.up(point, time + 50.0);
    };
    EXPECT_EQ(tap(START, 0.0).taps, 1);
    const TouchAction second = tap({560, 560}, 250.0);
    EXPECT_EQ(second.kind, Kind::Tap);
    EXPECT_EQ(second.taps, 2);
    EXPECT_EQ(second.point.x, START.x) << "RmlUi sees both at one place";
    EXPECT_EQ(tap(START, 400.0).taps, 1) << "the third one begins again";
    EXPECT_EQ(tap({700, 500}, 600.0).taps, 1) << "too far away";
    EXPECT_EQ(tap({700, 500}, 1300.0).taps, 1) << "too late";
}

TEST(Touch, ATapThatEndsTheRunOnPressesNothing)
{
    TouchGesture touch;
    double time = 0.0;
    drag(touch, TouchTarget::Scroll, {0, -300}, time);
    ASSERT_TRUE(touch.isRunningOn());
    const float first = touch.runOn(time += 16.0);
    EXPECT_GT(first, 0.0f);
    EXPECT_LT(touch.runOn(time += 16.0), first);
    touch.down(START, TouchTarget::Scroll, time);
    EXPECT_FALSE(touch.isRunningOn());
    EXPECT_EQ(touch.up(START, time += 50.0).kind, Kind::None);
    touch.down(START, TouchTarget::Scroll, time += 50.0);
    EXPECT_EQ(touch.up(START, time += 50.0).kind, Kind::Tap);

    drag(touch, TouchTarget::Scroll, {0, -300}, time);
    for (int i = 0; i < 400 && touch.isRunningOn(); ++i)
        touch.runOn(time += 16.0);
    EXPECT_FALSE(touch.isRunningOn());
}

TEST(Touch, AFingerThatRestsDoesNotThrow)
{
    TouchGesture touch;
    touch.down(START, TouchTarget::Scroll, 0.0);
    touch.move({500, 400}, 50.0);
    touch.up({500, 400}, 300.0);
    EXPECT_FALSE(touch.isRunningOn());
}
