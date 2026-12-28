#include <logic/touch_gesture.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace desktop
{
namespace
{
constexpr float DECISION_DISTANCE = 12.0f; /// dp, about 2 mm
constexpr float SIDEWAYS = 1.5f; /// so much more sideways than up or down
constexpr float DOUBLE_TAP_DISTANCE = 48.0f; /// dp, about 8 mm
constexpr double DOUBLE_TAP_TIME = 500.0; /// as RmlUi has it
constexpr double SPEED_TIME = 100.0;
constexpr double REST_TIME = 60.0; /// a finger that rests before it lets go does not throw
constexpr float LEAST_THROW = 0.05f; /// dp for each millisecond
constexpr float FASTEST_THROW = 8.0f;
constexpr float SLOWEST_RUN = 0.02f;
constexpr double RUN_ON_TIME = 325.0;

float distance(model::Point a, model::Point b)
{
    return std::hypot(a.x - b.x, a.y - b.y);
}
}

void TouchGesture::setScale(float scale)
{
    m_scale = scale;
}

void TouchGesture::down(model::Point point, TouchTarget target, double time)
{
    m_ends_run_on = isRunningOn();
    stopRunningOn();
    m_state = State::Undecided;
    m_target = target;
    m_start = m_last = point;
    m_samples.clear();
    remember(point.y, time);
}

TouchAction TouchGesture::move(model::Point point, double time)
{
    const float moved = m_last.y - point.y;
    switch (m_state)
    {
    case State::Idle:
    case State::Ignored: return {};
    case State::Moving:
        m_last = point;
        return {.kind = TouchAction::Kind::Move, .start = m_start, .point = point};
    case State::Scrolling:
        m_last = point;
        remember(point.y, time);
        return {.kind = TouchAction::Kind::Scroll, .start = m_start, .point = point, .distance = moved};
    case State::Undecided: break;
    }
    remember(point.y, time);
    if (distance(point, m_start) < DECISION_DISTANCE * m_scale)
        return {};
    m_last_tap.reset();
    m_last = point;
    const bool is_sideways = std::abs(point.x - m_start.x) >= SIDEWAYS * std::abs(point.y - m_start.y);
    if (m_target == TouchTarget::Free || (m_target == TouchTarget::Sideways && is_sideways))
    {
        m_state = State::Moving;
        return {.kind = TouchAction::Kind::Press, .start = m_start, .point = point};
    }
    m_state = is_sideways ? State::Ignored : State::Scrolling;
    return {.kind = is_sideways ? TouchAction::Kind::None : TouchAction::Kind::Scroll, .start = m_start, .point = point};
}

TouchAction TouchGesture::up(model::Point point, double time)
{
    const State state = std::exchange(m_state, State::Idle);
    if (state == State::Moving)
        return {.kind = TouchAction::Kind::Release, .start = m_start, .point = point};
    if (state == State::Scrolling)
    {
        const float speed = speedAt(time);
        if (std::abs(speed) >= LEAST_THROW * m_scale)
        {
            m_speed = std::clamp(speed, -FASTEST_THROW * m_scale, FASTEST_THROW * m_scale);
            m_run_on_time = time;
        }
        return {};
    }
    if (state != State::Undecided || m_ends_run_on)
        return {};
    const bool is_second = m_last_tap && time - m_last_tap->time <= DOUBLE_TAP_TIME &&
        distance(m_last_tap->point, m_start) <= DOUBLE_TAP_DISTANCE * m_scale;
    // The second one goes where the first one was, because RmlUi allows only the distance of a mouse.
    const model::Point place = is_second ? m_last_tap->point : m_start;
    if (is_second)
        m_last_tap.reset();
    else
        m_last_tap = Tap{place, time};
    return {.kind = TouchAction::Kind::Tap, .start = place, .point = place, .taps = is_second ? 2 : 1};
}

TouchAction TouchGesture::cancel()
{
    stopRunningOn();
    m_last_tap.reset();
    if (std::exchange(m_state, State::Idle) != State::Moving)
        return {};
    return {.kind = TouchAction::Kind::Release, .start = m_start, .point = m_last};
}

bool TouchGesture::isRunningOn() const
{
    return m_speed != 0.0f;
}

float TouchGesture::runOn(double time)
{
    const double passed = std::max(0.0, time - std::exchange(m_run_on_time, time));
    const float left = float(std::exp(-passed / RUN_ON_TIME));
    const float distance = m_speed * float(RUN_ON_TIME) * (1.0f - left);
    m_speed *= left;
    if (std::abs(m_speed) < SLOWEST_RUN * m_scale)
        stopRunningOn();
    return distance;
}

void TouchGesture::stopRunningOn()
{
    m_speed = 0.0f;
}

void TouchGesture::remember(float y, double time)
{
    m_samples.push_back({y, time});
    while (m_samples.size() > 2 && time - m_samples.front().time > SPEED_TIME)
        m_samples.pop_front();
}

float TouchGesture::speedAt(double time) const
{
    const Sample & first = m_samples.front();
    const Sample & last = m_samples.back();
    if (time - last.time > REST_TIME || last.time <= first.time)
        return 0.0f;
    return (first.y - last.y) / float(last.time - first.time);
}
}
