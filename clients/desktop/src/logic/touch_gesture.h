#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <vector>
#include <model/image.h>

namespace desktop
{
/// What a finger can move at the place it touches.
enum class TouchTarget
{
    Scroll, /// only the area around it
    ScrollAcross, /// the same, but it goes left and right
    Sideways, /// a slider when it goes sideways or has rested on it, otherwise the area around it
    Grab, /// what lies there, in every direction, as finely as a slider
    GrabOnPhoto, /// the same, and two fingers zoom the photo under it
    Free, /// what lies there, in every direction, without a hold
    Photo /// the same, and two fingers zoom it
};

struct TouchAction
{
    enum class Kind
    {
        None,
        Tap,
        Press, /// at the start, and then a move to the point
        Move,
        Release,
        TakeBack, /// a second finger has come, or the system took the fingers away: what was pressed ends as if it had not begun
        Scroll,
        Pinch, /// from the start to the point, larger by the factor
        PinchEnd,
        Hold /// a finger rests at the point
    };

    Kind kind = Kind::None;
    model::Point start = {};
    model::Point point = {};
    int taps = 1; /// 2 for a double tap
    float distance = 0.0f; /// to scroll down by, or to the right
    double factor = 1.0;
};

/// Whether a tap was meant for the photo that has come after the tap before. Times are in milliseconds.
bool isForNewPhoto(double pressed_at, double came_at);

/// Decides once for each touch whether a finger taps, moves something or scrolls. Nothing is pressed before that is
/// certain, so scrolling never changes a setting. A second finger ends that. Two fingers zoom a photo when both began on it, and otherwise do
/// nothing. After them nothing is pressed until all have gone. Times are in milliseconds.
class TouchGesture
{
public:
    /// Pixels for each dp.
    void setScale(float scale);
    /// Until a finger that rests on a slider, or on something else that it can grab, has it.
    void setGrabHold(double time);

    TouchAction down(uint64_t finger, model::Point point, TouchTarget target, double time);
    TouchAction move(uint64_t finger, model::Point point, double time);
    TouchAction up(uint64_t finger, model::Point point, double time);
    /// The system took the fingers away.
    TouchAction cancel();
    /// The same, but what has moved stays there.
    TouchAction letGo();

    /// When a finger that rests becomes a Hold, or takes hold of its target.
    std::optional<double> holdDue() const;
    /// Once for each touch.
    TouchAction hold(double time);
    /// The Hold did something, so nothing else follows from this touch. Without this call it can still become a tap or a movement.
    void holdWasUsed();

    /// After a finger has let go while it scrolled.
    bool isRunningOn() const;
    /// How far it has scrolled since the last call.
    float runOn(double time);
    void stopRunningOn();
private:
    enum class State
    {
        Idle,
        Undecided,
        Moving,
        Scrolling,
        Pinching,
        Ignored
    };
    struct Finger
    {
        uint64_t id = 0;
        model::Point point;
    };
    struct Sample
    {
        float place = 0.0f; /// in the direction that scrolls
        double time = 0.0;
    };
    struct Tap
    {
        model::Point point;
        double time = 0.0;
    };

    TouchAction addFinger(TouchTarget target);
    /// What the finger does from here on begins at the start, so nothing jumps.
    TouchAction grab(model::Point point);
    bool isSecondTap(model::Point point, double time) const;
    model::Point withoutSlip(model::Point point) const;
    TouchAction pinch(Finger & finger, model::Point point);
    /// Of the two oldest fingers.
    model::Point middle() const;
    float spread() const;
    void remember(model::Point point, double time);
    /// In the direction that scrolls.
    float along(model::Point point) const;
    float speedAt(double time) const;

    float m_scale = 1.0f;
    double m_grab_hold = 300.0;
    State m_state = State::Idle;
    TouchTarget m_target = TouchTarget::Scroll;
    std::vector<Finger> m_fingers; /// all that touch, the oldest first
    double m_down_time = 0.0;
    std::optional<double> m_hold_due;
    float m_first_spread = 0.0f;
    bool m_is_zooming = false; /// the fingers have moved apart or together, not only aside
    model::Point m_start{};
    model::Point m_last{};
    model::Point m_slip{}; /// how far the finger had gone before it took hold of its target
    bool m_ends_run_on = false;
    std::deque<Sample> m_samples; /// the last moments of scrolling
    std::optional<Tap> m_last_tap;
    float m_speed = 0.0f; /// of the run-on, in pixels for each millisecond
    double m_run_on_time = 0.0;
};
}
