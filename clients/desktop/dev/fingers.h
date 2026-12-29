#pragma once

#include <functional>
#include <app/dialogs.h>
#include <dev/script.h>

namespace desktop::dev
{
inline constexpr SDL_FingerID FIRST = 1, SECOND = 2;

/// Touches the window like a person.
class Fingers
{
public:
    explicit Fingers(Script & script) : m_script(script) {}

    void down(SDL_FingerID finger, model::Point point) { send(SDL_EVENT_FINGER_DOWN, finger, point); }
    void up(SDL_FingerID finger, model::Point point) { send(SDL_EVENT_FINGER_UP, finger, point); }
    void cancel(SDL_FingerID finger, model::Point point) { send(SDL_EVENT_FINGER_CANCELED, finger, point); }
    void move(SDL_FingerID finger, model::Point from, model::Point to)
    {
        for (int i = 1; i <= 10; ++i)
            send(SDL_EVENT_FINGER_MOTION, finger, {from.x + (to.x - from.x) * float(i) / 10.0f, from.y + (to.y - from.y) * float(i) / 10.0f});
    }
    void tap(model::Point point)
    {
        down(FIRST, point);
        up(FIRST, point);
        m_script.settle();
    }
    /// Moves two fingers apart and says how much the zoom has grown.
    double pinch(const std::function<const View &()> & view, model::Point middle)
    {
        const model::Point left{middle.x - 40.0f, middle.y}, right{middle.x + 40.0f, middle.y};
        const double before = view().zoom();
        down(FIRST, left);
        down(SECOND, right);
        move(FIRST, left, {left.x - 60.0f, left.y});
        move(SECOND, right, {right.x + 60.0f, right.y});
        const PixelRect place = view().place({});
        up(FIRST, {left.x - 60.0f, left.y});
        up(SECOND, {right.x + 60.0f, right.y});
        m_script.settle();
        return view().place({}) == place && !view().isMoving() ? view().zoom() / before : 0.0;
    }
    bool hold(model::Point point, Application & application)
    {
        down(FIRST, point);
        m_script.runFor(650);
        const bool is_open = application.dialogs().isMenu();
        up(FIRST, point);
        m_script.settle();
        return is_open && application.dialogs().isMenu();
    }
private:
    void send(SDL_EventType type, SDL_FingerID finger, model::Point point)
    {
        m_script.finger(type, finger, point);
        m_script.runFor(8);
    }

    Script & m_script;
};
}
