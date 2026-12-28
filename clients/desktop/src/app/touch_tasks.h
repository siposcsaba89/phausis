#pragma once

#include <functional>
#include <app/part.h>

namespace desktop
{
/// How the window reacts to fingers. The mouse and the pen need none of it.
class TouchTasks final : public Part
{
public:
    TouchTasks(const Shared & shared, std::function<bool()> is_for_fingers);

    std::vector<DialogField> settings(const Texts & texts) override;
private:
    std::vector<MenuItem> holds() const;

    const Shared & m_shared;
    std::function<bool()> m_is_for_fingers;
};
}
