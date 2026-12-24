#pragma once

#include "app/part.h"

namespace desktop
{
/// The list of the help button, and the manual.
class HelpTasks final : public Part
{
public:
    explicit HelpTasks(const Shared & shared);

    void addActions(Actions & actions) override;
    bool openList(std::string_view name, Rml::Element & button) override;
private:
    void openManual() const;

    const Shared & m_shared;
};
}
