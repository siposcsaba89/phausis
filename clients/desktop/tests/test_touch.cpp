#include <gtest/gtest.h>
#include <logic/popup.h>
#include <logic/touch_gesture.h>
#include <logic/view.h>

using namespace desktop;
using Kind = TouchAction::Kind;

namespace
{
constexpr model::Point START{500, 500};
constexpr uint64_t FIRST = 7, SECOND = 3;

/// Moves in small steps, as a finger does, and gives every kind of action that came.
std::vector<Kind> drag(TouchGesture & touch, TouchTarget target, model::Point way, double & time)
{
    std::vector<Kind> kinds;
    const auto add = [&](const TouchAction & action) {
        if (action.kind != Kind::None && (kinds.empty() || kinds.back() != action.kind))
            kinds.push_back(action.kind);
    };
    touch.down(FIRST, START, target, time);
    for (int i = 1; i <= 20; ++i)
        add(touch.move(FIRST, {START.x + way.x * i / 20, START.y + way.y * i / 20}, time += 8.0));
    add(touch.up(FIRST, {START.x + way.x, START.y + way.y}, time += 8.0));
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

TEST(Touch, TheValueIsAboveTheFingerAndInTheWindow)
{
    const model::Size window{1000, 800};
    EXPECT_EQ(placeAboveFinger({500.0f, 400.0f}, 400.0f, {100.0f, 50.0f}, window, 1.0f), (model::Point{450.0f, 310.0f}));
    EXPECT_EQ(placeAboveFinger({990.0f, 60.0f}, 60.0f, {100.0f, 50.0f}, window, 1.0f), (model::Point{892.0f, 8.0f}));
    EXPECT_EQ(placeAboveFinger({10.0f, 430.0f}, 400.0f, {100.0f, 50.0f}, window, 1.0f), (model::Point{8.0f, 318.0f}));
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

TEST(Touch, ASliderStartsEarlyWhenTheFingerClearlyGoesSideways)
{
    const auto first = [](TouchTarget target, model::Point to) {
        TouchGesture touch;
        touch.down(FIRST, START, target, 0.0);
        return touch.move(FIRST, to, 10.0).kind;
    };
    EXPECT_EQ(first(TouchTarget::Sideways, {507, 502}), Kind::Press);
    EXPECT_EQ(first(TouchTarget::Sideways, {505, 500}), Kind::None) << "a tap may slip a little";
    EXPECT_EQ(first(TouchTarget::Sideways, {507, 504}), Kind::None) << "it could become scrolling";
    EXPECT_EQ(first(TouchTarget::Scroll, {507, 500}), Kind::None);
}

TEST(Touch, AFingerThatRestsOnASliderMovesItFinely)
{
    TouchGesture touch;
    touch.down(FIRST, START, TouchTarget::Sideways, 1000.0);
    EXPECT_EQ(touch.move(FIRST, {503, 502}, 1100.0).kind, Kind::None);
    EXPECT_EQ(touch.hold(1250.0).kind, Kind::None);
    const TouchAction press = touch.hold(1300.0);
    EXPECT_EQ(press.kind, Kind::Press);
    EXPECT_EQ(press.point, START);
    EXPECT_FALSE(touch.holdDue());
    const TouchAction move = touch.move(FIRST, {504, 502}, 1400.0);
    EXPECT_EQ(move.kind, Kind::Move);
    EXPECT_EQ(move.point.x, START.x + 1);
    const TouchAction release = touch.up(FIRST, {504, 502}, 1500.0);
    EXPECT_EQ(release.kind, Kind::Release);
    EXPECT_EQ(release.point.x, START.x + 1);

    touch.down(FIRST, START, TouchTarget::Sideways, 2000.0);
    EXPECT_EQ(touch.move(FIRST, {500, 520}, 2100.0).kind, Kind::Scroll);
    EXPECT_EQ(touch.hold(2400.0).kind, Kind::None) << "it scrolls already";
    touch.cancel();

    touch.setGrabHold(500.0);
    touch.down(FIRST, START, TouchTarget::Sideways, 3000.0);
    EXPECT_EQ(touch.hold(3400.0).kind, Kind::None);
    EXPECT_EQ(touch.hold(3500.0).kind, Kind::Press);
    touch.cancel();

    touch.setGrabHold(0.0);
    touch.down(FIRST, START, TouchTarget::Sideways, 4000.0);
    EXPECT_EQ(touch.hold(4000.0).kind, Kind::Press);
    EXPECT_EQ(touch.move(FIRST, {500, 540}, 4010.0).kind, Kind::Move) << "it does not scroll";
}

TEST(Touch, WhatAFingerCanGrabMovesFinelyInEveryDirection)
{
    for (const TouchTarget target : {TouchTarget::Grab, TouchTarget::GrabOnPhoto})
    {
        TouchGesture touch;
        touch.setGrabHold(100.0);
        touch.down(FIRST, START, target, 1000.0);
        EXPECT_EQ(touch.move(FIRST, {502, 503}, 1050.0).kind, Kind::None);
        const TouchAction press = touch.hold(1100.0);
        EXPECT_EQ(press.kind, Kind::Press);
        EXPECT_EQ(press.point, START);
        EXPECT_EQ(touch.move(FIRST, {502, 504}, 1200.0).point, (model::Point{500, 501}));
        EXPECT_EQ(touch.up(FIRST, {502, 504}, 1500.0).point, (model::Point{500, 501}));

        touch.down(FIRST, START, target, 3000.0);
        EXPECT_EQ(touch.move(FIRST, {500, 505}, 3010.0).kind, Kind::None);
        const TouchAction early = touch.move(FIRST, {500, 507}, 3020.0);
        EXPECT_EQ(early.kind, Kind::Press);
        EXPECT_EQ(early.point, START) << "it does not jump";
        EXPECT_EQ(touch.move(FIRST, {500, 508}, 3030.0).point, (model::Point{500, 501}));
        EXPECT_EQ(touch.cancel().kind, Kind::TakeBack);
        EXPECT_EQ(touch.up(FIRST, {500, 508}, 3040.0).kind, Kind::None);

        touch.down(FIRST, START, target, 5000.0);
        ASSERT_EQ(touch.hold(5100.0).kind, Kind::Press);
        EXPECT_EQ(touch.letGo().kind, Kind::Release);

        touch.down(FIRST, START, target, 7000.0);
        ASSERT_EQ(touch.hold(7100.0).kind, Kind::Press);
        EXPECT_EQ(touch.down(SECOND, {700, 500}, TouchTarget::Photo, 7150.0).kind, Kind::TakeBack);
        touch.move(SECOND, {740, 500}, 7160.0);
        EXPECT_EQ(touch.move(SECOND, {780, 500}, 7170.0).kind, target == TouchTarget::Grab ? Kind::None : Kind::Pinch);
    }
}

TEST(Touch, ATapThatHasGrabbedIsStillHalfOfADoubleTap)
{
    TouchGesture touch;
    touch.setGrabHold(100.0);
    touch.down(FIRST, START, TouchTarget::Grab, 1000.0);
    ASSERT_EQ(touch.hold(1100.0).kind, Kind::Press);
    ASSERT_EQ(touch.up(FIRST, {501, 500}, 1150.0).kind, Kind::Release);
    touch.down(FIRST, {515, 510}, TouchTarget::Grab, 1300.0);
    EXPECT_EQ(touch.hold(1420.0).kind, Kind::None);
    const TouchAction second = touch.up(FIRST, {515, 510}, 1430.0);
    EXPECT_EQ(second.kind, Kind::Tap);
    EXPECT_EQ(second.taps, 2);
    EXPECT_EQ(second.point, START);

    touch.down(FIRST, START, TouchTarget::Grab, 3000.0);
    ASSERT_EQ(touch.hold(3100.0).kind, Kind::Press);
    touch.up(FIRST, START, 3600.0);
    touch.down(FIRST, START, TouchTarget::Grab, 3700.0);
    EXPECT_EQ(touch.hold(3800.0).kind, Kind::Press) << "the first one was no tap";
}

TEST(Touch, TheDecisionStays)
{
    TouchGesture touch;
    touch.down(FIRST, START, TouchTarget::Sideways, 0.0);
    EXPECT_EQ(touch.move(FIRST, {505, 503}, 10.0).kind, Kind::None);
    EXPECT_EQ(touch.move(FIRST, {502, 520}, 20.0).kind, Kind::Scroll);
    EXPECT_EQ(touch.move(FIRST, {900, 520}, 30.0).kind, Kind::Scroll);
    EXPECT_EQ(touch.up(FIRST, {900, 520}, 500.0).kind, Kind::None);

    touch.down(FIRST, START, TouchTarget::Sideways, 1000.0);
    const TouchAction press = touch.move(FIRST, {520, 502}, 1010.0);
    EXPECT_EQ(press.kind, Kind::Press);
    EXPECT_EQ(press.start.x, START.x);
    EXPECT_EQ(press.point.x, START.x) << "the value does not jump";
    const TouchAction move = touch.move(FIRST, {521, 900}, 1020.0);
    EXPECT_EQ(move.kind, Kind::Move);
    EXPECT_EQ(move.point.x, START.x + 1);
    EXPECT_EQ(touch.cancel().kind, Kind::TakeBack);
    EXPECT_EQ(touch.up(FIRST, {520, 900}, 1030.0).kind, Kind::None);
}

TEST(Touch, ADoubleTapMayMissBySomeMillimetres)
{
    TouchGesture touch;
    touch.setScale(2.0f);
    const auto tap = [&](model::Point point, double time) {
        touch.down(FIRST, point, TouchTarget::Scroll, time);
        return touch.up(FIRST, point, time + 50.0);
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
    touch.down(FIRST, START, TouchTarget::Scroll, time);
    EXPECT_FALSE(touch.isRunningOn());
    EXPECT_EQ(touch.up(FIRST, START, time += 50.0).kind, Kind::None);
    touch.down(FIRST, START, TouchTarget::Scroll, time += 50.0);
    EXPECT_EQ(touch.up(FIRST, START, time += 50.0).kind, Kind::Tap);

    drag(touch, TouchTarget::Scroll, {0, -300}, time);
    for (int i = 0; i < 400 && touch.isRunningOn(); ++i)
        touch.runOn(time += 16.0);
    EXPECT_FALSE(touch.isRunningOn());
}

TEST(Touch, ARowScrollsSidewaysAndRunsOn)
{
    TouchGesture touch;
    double time = 0.0;
    drag(touch, TouchTarget::ScrollAcross, {-300, 0}, time);
    ASSERT_TRUE(touch.isRunningOn());
    EXPECT_GT(touch.runOn(time += 16.0), 0.0f);
    drag(touch, TouchTarget::ScrollAcross, {0, -300}, time);
    EXPECT_FALSE(touch.isRunningOn());
}

TEST(Touch, AFingerThatRestsDoesNotThrow)
{
    TouchGesture touch;
    touch.down(FIRST, START, TouchTarget::Scroll, 0.0);
    touch.move(FIRST, {500, 400}, 50.0);
    touch.up(FIRST, {500, 400}, 300.0);
    EXPECT_FALSE(touch.isRunningOn());
}

TEST(Touch, ASecondFingerTakesBackWhatTheFirstOneMoves)
{
    for (const TouchTarget target : {TouchTarget::Sideways, TouchTarget::Free, TouchTarget::Photo})
    {
        TouchGesture touch;
        touch.down(FIRST, START, target, 0.0);
        ASSERT_EQ(touch.move(FIRST, {560, 500}, 20.0).kind, Kind::Press);
        ASSERT_EQ(touch.move(FIRST, {600, 500}, 300.0).kind, Kind::Move);
        EXPECT_EQ(touch.down(SECOND, {900, 500}, TouchTarget::Sideways, 400.0).kind, Kind::TakeBack);
        EXPECT_EQ(touch.move(FIRST, {700, 500}, 420.0).kind, Kind::None);
        EXPECT_EQ(touch.move(SECOND, {1000, 500}, 430.0).kind, Kind::None);
        EXPECT_EQ(touch.up(FIRST, {700, 500}, 440.0).kind, Kind::None);
        EXPECT_EQ(touch.down(FIRST, START, target, 450.0).kind, Kind::None) << "the other finger is still there";
        EXPECT_EQ(touch.up(FIRST, START, 460.0).kind, Kind::None);
        EXPECT_EQ(touch.up(SECOND, {1000, 500}, 470.0).kind, Kind::None);
        touch.down(FIRST, START, target, 1500.0);
        EXPECT_EQ(touch.up(FIRST, START, 1550.0).kind, Kind::Tap);
    }
    TouchGesture touch;
    touch.down(FIRST, START, TouchTarget::Scroll, 0.0);
    ASSERT_EQ(touch.move(FIRST, {500, 400}, 20.0).kind, Kind::Scroll);
    EXPECT_EQ(touch.down(SECOND, {900, 500}, TouchTarget::Scroll, 30.0).kind, Kind::None);
    touch.up(SECOND, {900, 500}, 35.0);
    touch.up(FIRST, {500, 300}, 40.0);
    EXPECT_FALSE(touch.isRunningOn());
}

TEST(Touch, TwoFingersKeepWhatLiesUnderThem)
{
    View view;
    view.setPhoto({6000, 4000});
    view.setCanvas({1200, 800});
    TouchGesture touch;
    const auto follow = [&](const TouchAction & action) {
        if (action.kind == Kind::Pinch)
            view.pinch(action.factor, action.start, action.point);
        else if (action.kind == Kind::PinchEnd)
            view.letGo();
        else
            EXPECT_EQ(action.kind, Kind::None);
    };
    model::Point a{500, 300}, b{700, 400};
    follow(touch.down(FIRST, a, TouchTarget::Photo, 0.0));
    follow(touch.down(SECOND, b, TouchTarget::Photo, 5.0));
    double time = 10.0;
    const auto moveBoth = [&](model::Point first, model::Point second) {
        for (int i = 1; i <= 50; ++i)
        {
            const auto between = [i](model::Point from, model::Point to) {
                return model::Point{from.x + (to.x - from.x) * float(i) / 50.0f, from.y + (to.y - from.y) * float(i) / 50.0f};
            };
            follow(touch.move(FIRST, between(a, first), time += 4.0));
            follow(touch.move(SECOND, between(b, second), time += 4.0));
        }
        a = first;
        b = second;
    };
    moveBoth({502, 302}, {702, 402});
    EXPECT_TRUE(view.isFit()) << "fingers that only tremble do not zoom";
    moveBoth({200, 200}, {900, 600});
    EXPECT_TRUE(view.isMoving());
    EXPECT_FALSE(view.isAnimated());
    const double zoom = view.zoom();
    EXPECT_GT(zoom, view.fitZoom() * 3.0);
    const model::Point middle{(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f};
    const model::Point under = *view.photoPoint(middle);
    moveBoth({150, 150}, {1000, 650});
    const model::Point moved = *view.photoPoint({(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f});
    EXPECT_NEAR(moved.x, under.x, 0.001f);
    EXPECT_NEAR(moved.y, under.y, 0.001f);

    const PixelRect before = view.place({});
    follow(touch.up(FIRST, a, time += 4.0));
    follow(touch.move(SECOND, {b.x + 1.0f, b.y}, time += 4.0));
    EXPECT_NEAR(view.place({}).x, before.x + 1.0f, 1.01f);
    EXPECT_NEAR(view.place({}).y, before.y, 1.01f);
    EXPECT_EQ(view.place({}).width, before.width);
    follow(touch.down(FIRST, {100, 700}, TouchTarget::Photo, time += 4.0));
    EXPECT_NEAR(view.place({}).x, before.x + 1.0f, 1.01f);
    follow(touch.up(SECOND, b, time += 4.0));
    follow(touch.up(FIRST, {100, 700}, time += 4.0));
    EXPECT_FALSE(view.isMoving());
    EXPECT_EQ(view.place({}).width, before.width);
}

TEST(Touch, TwoFingersZoomAsFarAsTheWheel)
{
    View pinched, wheeled;
    for (View * view : {&pinched, &wheeled})
    {
        view->setPhoto({6000, 4000});
        view->setCanvas({1200, 800});
    }
    const model::Point middle{600, 400};
    for (int i = 0; i < 100; ++i)
    {
        pinched.pinch(1.1, middle, middle);
        wheeled.zoomBy(1.1, middle);
    }
    while (wheeled.isAnimated())
        wheeled.animate(20.0);
    EXPECT_DOUBLE_EQ(pinched.zoom(), wheeled.zoom());
    for (int i = 0; i < 200; ++i)
        pinched.pinch(0.9, middle, {610, 410});
    EXPECT_TRUE(pinched.isFit());
}

TEST(Touch, AFingerThatRestsIsHeldOnce)
{
    TouchGesture touch;
    const auto kindAt = [&](double time) { return touch.hold(time).kind; };
    touch.down(FIRST, START, TouchTarget::Photo, 1000.0);
    ASSERT_TRUE(touch.holdDue());
    EXPECT_EQ(touch.move(FIRST, {505, 503}, 1200.0).kind, Kind::None);
    EXPECT_EQ(kindAt(1400.0), Kind::None);
    const TouchAction hold = touch.hold(1500.0);
    EXPECT_EQ(hold.kind, Kind::Hold);
    EXPECT_EQ(hold.point.x, START.x);
    touch.holdWasUsed();
    EXPECT_FALSE(touch.holdDue());
    EXPECT_EQ(touch.move(FIRST, {700, 500}, 1600.0).kind, Kind::None);
    EXPECT_EQ(touch.up(FIRST, {700, 500}, 1700.0).kind, Kind::None);

    touch.down(FIRST, START, TouchTarget::Scroll, 2000.0);
    EXPECT_EQ(kindAt(2600.0), Kind::Hold);
    EXPECT_EQ(kindAt(3200.0), Kind::None);
    EXPECT_EQ(touch.up(FIRST, START, 3300.0).kind, Kind::Tap) << "nothing came of it, as on a button";

    for (const TouchTarget target : {TouchTarget::Scroll, TouchTarget::Sideways})
    {
        touch.down(FIRST, START, target, 5000.0);
        touch.move(FIRST, target == TouchTarget::Scroll ? model::Point{500, 530} : model::Point{530, 500}, 5100.0);
        EXPECT_EQ(kindAt(6000.0), Kind::None);
        touch.cancel();
    }
    touch.down(FIRST, START, TouchTarget::Photo, 7000.0);
    touch.down(SECOND, {600, 600}, TouchTarget::Photo, 7100.0);
    EXPECT_EQ(kindAt(8000.0), Kind::None);
    EXPECT_EQ(touch.cancel().kind, Kind::PinchEnd);
    EXPECT_FALSE(touch.holdDue());
}

TEST(Touch, ADoubleTapOnAMarkIsNotForTheNextPhoto)
{
    EXPECT_FALSE(isForNewPhoto(990.0, 1000.0)) << "pressed while the first tap was still handled";
    EXPECT_FALSE(isForNewPhoto(1150.0, 1000.0));
    EXPECT_TRUE(isForNewPhoto(1400.0, 1000.0));
}
