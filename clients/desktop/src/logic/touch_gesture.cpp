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
constexpr float EARLY_DISTANCE = 6.0f; /// dp, about 1 mm, for a finger that clearly moves a slider and does not scroll
constexpr float CLEARLY_SIDEWAYS = 3.0f;
constexpr float DOUBLE_TAP_DISTANCE = 48.0f; /// dp, about 8 mm
constexpr double DOUBLE_TAP_TIME = 500.0; /// as RmlUi has it
constexpr double SPEED_TIME = 100.0;
constexpr double REST_TIME = 60.0; /// a finger that rests before it lets go does not throw
constexpr float LEAST_THROW = 0.05f; /// dp for each millisecond
constexpr float FASTEST_THROW = 8.0f;
constexpr float SLOWEST_RUN = 0.02f;
constexpr double RUN_ON_TIME = 325.0;
constexpr double HOLD_TIME = 500.0;
constexpr double GRAB_TIME = 300.0; /// until a finger that rests on a slider has it
constexpr float SMALLEST_SPREAD = 24.0f; /// dp; nearer fingers would zoom wildly

float distance(model::Point a, model::Point b)
{
    return std::hypot(a.x - b.x, a.y - b.y);
}

bool isSideways(model::Point from, model::Point to, float times)
{
    return std::abs(to.x - from.x) >= times * std::abs(to.y - from.y);
}
}

void TouchGesture::setScale(float scale)
{
    m_scale = scale;
}

TouchAction TouchGesture::down(uint64_t finger, model::Point point, TouchTarget target, double time)
{
    std::erase_if(m_fingers, [&](const Finger & other) { return other.id == finger; });
    m_fingers.push_back({finger, point});
    if (m_fingers.size() > 1)
        return addFinger(target);
    m_ends_run_on = isRunningOn();
    stopRunningOn();
    m_state = State::Undecided;
    m_target = target;
    m_start = m_last = point;
    m_slip = {};
    m_samples.clear();
    remember(point.y, time);
    if (!m_ends_run_on)
        m_hold_due = time + (target == TouchTarget::Sideways ? GRAB_TIME : HOLD_TIME);
    return {};
}

TouchAction TouchGesture::addFinger(TouchTarget target)
{
    m_hold_due.reset();
    m_last_tap.reset();
    m_is_zooming = false;
    m_first_spread = spread();
    if (m_state == State::Pinching || m_state == State::Ignored)
        return {};
    const bool is_on_photo = m_target == TouchTarget::Photo && target == TouchTarget::Photo;
    const State before = std::exchange(m_state, is_on_photo ? State::Pinching : State::Ignored);
    return {.kind = before == State::Moving ? TouchAction::Kind::TakeBack : TouchAction::Kind::None, .start = m_start, .point = m_last};
}

TouchAction TouchGesture::grabSlider(model::Point point)
{
    m_state = State::Moving;
    m_last_tap.reset();
    m_slip = {point.x - m_start.x, point.y - m_start.y};
    m_last = m_start;
    return {.kind = TouchAction::Kind::Press, .start = m_start, .point = m_start};
}

model::Point TouchGesture::withoutSlip(model::Point point) const
{
    return {point.x - m_slip.x, point.y - m_slip.y};
}

TouchAction TouchGesture::pinch(Finger & finger, model::Point point)
{
    const model::Point from = middle();
    const float spread_before = spread();
    finger.point = point;
    const model::Point to = middle();
    double factor = 1.0;
    if (m_is_zooming)
        factor = spread() / spread_before;
    else if (m_fingers.size() > 1)
        m_is_zooming = std::abs(spread() - m_first_spread) >= DECISION_DISTANCE * m_scale;
    if (from.x == to.x && from.y == to.y && factor == 1.0)
        return {};
    return {.kind = TouchAction::Kind::Pinch, .start = from, .point = to, .factor = factor};
}

model::Point TouchGesture::middle() const
{
    const model::Point a = m_fingers.front().point, b = m_fingers.size() > 1 ? m_fingers[1].point : a;
    return {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f};
}

float TouchGesture::spread() const
{
    const float apart = m_fingers.size() > 1 ? distance(m_fingers[0].point, m_fingers[1].point) : 0.0f;
    return std::max(apart, SMALLEST_SPREAD * m_scale);
}

TouchAction TouchGesture::move(uint64_t finger, model::Point point, double time)
{
    const auto moving = std::ranges::find(m_fingers, finger, &Finger::id);
    if (moving == m_fingers.end())
        return {};
    if (m_state == State::Pinching)
        return pinch(*moving, point);
    moving->point = point;
    const float moved = m_last.y - point.y;
    switch (m_state)
    {
    case State::Idle:
    case State::Pinching:
    case State::Ignored: return {};
    case State::Moving:
        m_last = withoutSlip(point);
        return {.kind = TouchAction::Kind::Move, .start = m_start, .point = m_last};
    case State::Scrolling:
        m_last = point;
        remember(point.y, time);
        return {.kind = TouchAction::Kind::Scroll, .start = m_start, .point = point, .distance = moved};
    case State::Undecided: break;
    }
    remember(point.y, time);
    const bool grabs_early = m_target == TouchTarget::Sideways && isSideways(m_start, point, CLEARLY_SIDEWAYS);
    if (distance(point, m_start) < (grabs_early ? EARLY_DISTANCE : DECISION_DISTANCE) * m_scale)
        return {};
    m_hold_due.reset();
    m_last_tap.reset();
    m_last = point;
    const bool is_sideways = isSideways(m_start, point, SIDEWAYS);
    if (m_target == TouchTarget::Sideways && is_sideways)
        return grabSlider(point);
    if (m_target == TouchTarget::Free || m_target == TouchTarget::Photo)
    {
        m_state = State::Moving;
        return {.kind = TouchAction::Kind::Press, .start = m_start, .point = point};
    }
    m_state = is_sideways ? State::Ignored : State::Scrolling;
    return {.kind = is_sideways ? TouchAction::Kind::None : TouchAction::Kind::Scroll, .start = m_start, .point = point};
}

TouchAction TouchGesture::up(uint64_t finger, model::Point point, double time)
{
    if (std::erase_if(m_fingers, [&](const Finger & other) { return other.id == finger; }) == 0)
        return {};
    if (!m_fingers.empty())
    {
        m_is_zooming = false;
        m_first_spread = spread();
        return {};
    }
    m_hold_due.reset();
    const State state = std::exchange(m_state, State::Idle);
    if (state == State::Moving)
        return {.kind = TouchAction::Kind::Release, .start = m_start, .point = withoutSlip(point)};
    if (state == State::Pinching)
        return {.kind = TouchAction::Kind::PinchEnd};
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
    m_hold_due.reset();
    m_fingers.clear();
    const State state = std::exchange(m_state, State::Idle);
    if (state == State::Pinching)
        return {.kind = TouchAction::Kind::PinchEnd};
    if (state != State::Moving)
        return {};
    return {.kind = TouchAction::Kind::Release, .start = m_start, .point = m_last};
}

std::optional<double> TouchGesture::holdDue() const
{
    return m_hold_due;
}

TouchAction TouchGesture::hold(double time)
{
    if (!m_hold_due || time < *m_hold_due)
        return {};
    m_hold_due.reset();
    if (m_target == TouchTarget::Sideways)
        return grabSlider(m_fingers.front().point);
    return {.kind = TouchAction::Kind::Hold, .start = m_start, .point = m_start};
}

void TouchGesture::holdWasUsed()
{
    m_state = State::Ignored;
    m_last_tap.reset();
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
