#pragma once

#include <deque>
#include <optional>
#include <model/image.h>

namespace desktop
{
/// What a finger can move at the place it touches.
enum class TouchTarget
{
    Scroll, /// only the area around it
    Sideways, /// a slider when it goes sideways, otherwise the area around it
    Free /// what lies there, in every direction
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
        Scroll
    };

    Kind kind = Kind::None;
    model::Point start = {};
    model::Point point = {};
    int taps = 1; /// 2 for a double tap
    float distance = 0.0f; /// to scroll down by
};

/// Decides once for each touch whether a finger taps, moves something or scrolls. Nothing is pressed before that is
/// certain, so scrolling never changes a setting. Times are in milliseconds.
class TouchGesture
{
public:
    /// Pixels for each dp.
    void setScale(float scale);

    void down(model::Point point, TouchTarget target, double time);
    TouchAction move(model::Point point, double time);
    TouchAction up(model::Point point, double time);
    /// The system took the finger away.
    TouchAction cancel();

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
        Ignored
    };
    struct Sample
    {
        float y = 0.0f;
        double time = 0.0;
    };
    struct Tap
    {
        model::Point point;
        double time = 0.0;
    };

    void remember(float y, double time);
    float speedAt(double time) const;

    float m_scale = 1.0f;
    State m_state = State::Idle;
    TouchTarget m_target = TouchTarget::Scroll;
    model::Point m_start{};
    model::Point m_last{};
    bool m_ends_run_on = false;
    std::deque<Sample> m_samples; /// the last moments of scrolling
    std::optional<Tap> m_last_tap;
    float m_speed = 0.0f; /// of the run-on, in pixels for each millisecond
    double m_run_on_time = 0.0;
};
}
