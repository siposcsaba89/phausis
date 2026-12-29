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
/// attribute "touch" of an element: "sideways", "grab", "free", "across" or "photo". For "curve" and "tool" it depends on the point.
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
        /// After each press: the finger has decided to move it, so from here on every pixel counts.
        std::function<void()> take_hold;
        /// Before the button goes up: what it has moved goes back.
        std::function<void()> take_back;
        /// With an action of the kind Pinch.
        std::function<void(const TouchAction &)> pinch;
        std::function<void()> end_pinch;
        /// A finger rests there. False when nothing came of it, then it can still tap.
        std::function<bool(model::Point)> hold;
        /// How long a finger rests on something it can grab until it has it, in milliseconds.
        std::function<int()> grab_hold;
        /// Something that is no scroll container goes to the right. False when it has reached its end.
        std::function<bool(float distance)> scroll_across;
    };

    struct Targets
    {
        std::function<TouchTarget(model::Point)> on_curve;
        std::function<TouchTarget(model::Point)> on_tool;
    };

    TouchInput(Rml::Context & context, Mouse mouse, Gestures gestures, Targets targets);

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
    Targets m_targets;
    TouchGesture m_gesture;
    Rml::ObserverPtr<Rml::Element> m_scrolled;
    bool m_goes_across = false;
    float m_rest = 0.0f; /// less than a pixel
};
}
