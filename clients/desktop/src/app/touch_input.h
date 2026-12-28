#pragma once

#include <cstdint>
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
/// Turns one finger on the window into the mouse or into scrolling, and passes on what only fingers do. What a finger can move says the
/// attribute "touch" of an element: "sideways", "free" or "photo".
class TouchInput
{
public:
    struct Mouse
    {
        std::function<void(model::Point)> move;
        std::function<void(bool is_down, int clicks)> button;
    };

    struct Gestures
    {
        /// Before the button goes up: what it has moved goes back.
        std::function<void()> take_back;
        /// With an action of the kind Pinch.
        std::function<void(const TouchAction &)> pinch;
        std::function<void()> end_pinch;
        /// A finger rests there. False when nothing came of it, then it can still tap.
        std::function<bool(model::Point)> hold;
        /// How long a finger rests on a slider until it has it, in milliseconds.
        std::function<int()> slider_hold;
    };

    /// The last function says what lies at a point of the curve.
    TouchInput(Rml::Context & context, Mouse mouse, Gestures gestures, std::function<TouchTarget(model::Point)> on_curve);

    /// False when it is no touch.
    bool take(const SDL_Event & event);
    void stop();

    bool isRunningOn() const;
    /// Before each frame.
    void runOn();
    /// In milliseconds of SDL, when holdIfDue() has something to do.
    std::optional<double> holdDue() const;
    void holdIfDue();
private:
    TouchTarget targetAt(model::Point point, Rml::Element * element) const;
    void touchDown(uint64_t finger, model::Point point, double time);
    void follow(const TouchAction & action);
    void scrollBy(float distance);

    Rml::Context & m_context;
    Mouse m_mouse;
    Gestures m_gestures;
    std::function<TouchTarget(model::Point)> m_on_curve;
    TouchGesture m_gesture;
    Rml::ObserverPtr<Rml::Element> m_scrolled;
    float m_rest = 0.0f; /// less than a pixel
};
}
