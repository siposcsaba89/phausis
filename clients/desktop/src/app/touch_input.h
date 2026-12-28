#pragma once

#include <functional>
#include <optional>
#include <RmlUi/Core/ObserverPtr.h>
#include <SDL3/SDL_events.h>
#include <logic/touch_gesture.h>

namespace Rml
{
class Context;
class Element;
}

namespace desktop
{
/// Turns the first finger on the window into the mouse or into scrolling. What it can move says the attribute "touch"
/// of an element: "sideways" or "free".
class TouchInput
{
public:
    struct Mouse
    {
        std::function<void(model::Point)> move;
        std::function<void(bool is_down, int clicks)> button;
    };

    /// The function says what lies at a point of the curve.
    TouchInput(Rml::Context & context, Mouse mouse, std::function<TouchTarget(model::Point)> on_curve);

    /// False when it is no touch.
    bool take(const SDL_Event & event);
    void stop();

    bool isRunningOn() const;
    /// Before each frame.
    void runOn();
private:
    TouchTarget targetAt(model::Point point, Rml::Element * element) const;
    void follow(const TouchAction & action);
    void scrollBy(float distance);

    Rml::Context & m_context;
    Mouse m_mouse;
    std::function<TouchTarget(model::Point)> m_on_curve;
    TouchGesture m_gesture;
    std::optional<SDL_FingerID> m_finger;
    Rml::ObserverPtr<Rml::Element> m_scrolled;
    float m_rest = 0.0f; /// less than a pixel
};
}
