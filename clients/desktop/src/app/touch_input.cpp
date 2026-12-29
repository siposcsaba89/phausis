#include <app/touch_input.h>

#include <cmath>
#include <utility>
#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Context.h>
#include <RmlUi/Core/Element.h>
#include <SDL3/SDL_timer.h>

namespace desktop
{
namespace
{
double milliseconds(uint64_t nanoseconds)
{
    return double(nanoseconds) * 1e-6;
}
}

TouchInput::TouchInput(Rml::Context & context, Mouse mouse, Gestures gestures, Targets targets) :
    m_context(context), m_mouse(std::move(mouse)), m_gestures(std::move(gestures)), m_targets(std::move(targets))
{
}

bool TouchInput::take(const SDL_Event & event)
{
    if (event.type != SDL_EVENT_FINGER_DOWN && event.type != SDL_EVENT_FINGER_MOTION && event.type != SDL_EVENT_FINGER_UP &&
        event.type != SDL_EVENT_FINGER_CANCELED)
        return false;
    const SDL_TouchFingerEvent & touch = event.tfinger;
    if (touch.touchID == SDL_MOUSE_TOUCHID || touch.touchID == SDL_PEN_TOUCHID) // these come as the mouse too
        return true;
    const Rml::Vector2i window = m_context.GetDimensions();
    const model::Point point{touch.x * float(window.x), touch.y * float(window.y)};
    const double time = milliseconds(touch.timestamp);
    follow(m_gesture.hold(time)); // the window may have been busy until now
    switch (event.type)
    {
    case SDL_EVENT_FINGER_DOWN: touchDown(touch.fingerID, point, time); break;
    case SDL_EVENT_FINGER_MOTION: follow(m_gesture.move(touch.fingerID, point, time)); break;
    case SDL_EVENT_FINGER_UP: follow(m_gesture.up(touch.fingerID, point, time)); break;
    default: follow(m_gesture.cancel()); break;
    }
    return true;
}

void TouchInput::touchDown(uint64_t finger, model::Point point, double time)
{
    Rml::Element * const element = m_context.GetElementAtPoint({point.x, point.y});
    Rml::Element * const scrolled = element ? element->GetClosestScrollableContainer() : nullptr;
    m_scrolled = scrolled ? scrolled->GetObserverPtr() : Rml::ObserverPtr<Rml::Element>();
    m_rest = 0.0f;
    m_gesture.setScale(m_context.GetDensityIndependentPixelRatio());
    m_gesture.setGrabHold(m_gestures.grab_hold());
    const TouchTarget target = targetAt(point, element);
    m_goes_across = target == TouchTarget::ScrollAcross;
    follow(m_gesture.down(finger, point, target, time));
}

void TouchInput::stop()
{
    follow(m_gesture.letGo());
}

bool TouchInput::isRunningOn() const
{
    return m_gesture.isRunningOn();
}

void TouchInput::runOn()
{
    if (m_gesture.isRunningOn())
        scrollBy(m_gesture.runOn(milliseconds(SDL_GetTicksNS())));
}

std::optional<double> TouchInput::holdDue() const
{
    return m_gesture.holdDue();
}

void TouchInput::holdIfDue()
{
    follow(m_gesture.hold(milliseconds(SDL_GetTicksNS())));
}

TouchTarget TouchInput::targetAt(model::Point point, Rml::Element * element) const
{
    bool can_be_dragged = false;
    for (; element; element = element->GetParentNode())
    {
        const Rml::String touch = element->GetAttribute<Rml::String>("touch", "");
        if (touch == "sideways")
            return TouchTarget::Sideways;
        if (touch == "grab")
            return TouchTarget::GrabOnPhoto;
        if (touch == "across")
            return TouchTarget::ScrollAcross;
        if (touch == "free")
            return TouchTarget::Free;
        if (touch == "photo")
            return TouchTarget::Photo;
        if (touch == "curve")
            return m_targets.on_curve(point);
        if (touch == "tool")
            return m_targets.on_tool(point);
        can_be_dragged |= element->GetTagName() == "scrollbarvertical" ||
            element->GetComputedValues().drag() != Rml::Style::Drag::None;
    }
    return can_be_dragged ? TouchTarget::Free : TouchTarget::Scroll;
}

void TouchInput::follow(const TouchAction & action)
{
    switch (action.kind)
    {
    case TouchAction::Kind::None: break;
    case TouchAction::Kind::Tap:
        m_mouse.move(action.start);
        m_mouse.button(true, action.taps);
        m_mouse.button(false, action.taps);
        break;
    case TouchAction::Kind::Press:
        m_mouse.move(action.start);
        m_mouse.button(true, 1);
        m_gestures.take_hold();
        m_mouse.move(action.point);
        break;
    case TouchAction::Kind::Move: m_mouse.move(action.point); break;
    case TouchAction::Kind::Release:
        m_mouse.move(action.point);
        m_mouse.button(false, 1);
        break;
    case TouchAction::Kind::TakeBack:
        m_gestures.take_back();
        m_mouse.button(false, 1);
        break;
    case TouchAction::Kind::Scroll: scrollBy(action.distance); break;
    case TouchAction::Kind::Pinch: m_gestures.pinch(action); break;
    case TouchAction::Kind::PinchEnd: m_gestures.end_pinch(); break;
    case TouchAction::Kind::Hold:
        if (m_gestures.hold(action.point))
            m_gesture.holdWasUsed();
        break;
    }
}

void TouchInput::scrollBy(float distance)
{
    const float whole = std::trunc(m_rest += distance);
    m_rest -= whole;
    if (whole == 0.0f)
        return;
    if (m_goes_across)
    {
        if (!m_gestures.scroll_across(whole))
            m_gesture.stopRunningOn();
        return;
    }
    const float before = m_scrolled ? m_scrolled->GetScrollTop() : 0.0f;
    if (m_scrolled)
        m_scrolled->SetScrollTop(before + whole);
    if (!m_scrolled || m_scrolled->GetScrollTop() == before)
        m_gesture.stopRunningOn();
}
}
