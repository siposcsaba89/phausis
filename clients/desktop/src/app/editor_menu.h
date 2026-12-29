#pragma once

#include <app/part.h>

namespace desktop
{
MenuItem menuItemOf(const Shared & shared, Action action, std::string label);

/// The list of a button for the rare actions of the editor, for a layout without room for them.
class EditorMenu final : public Part
{
public:
    explicit EditorMenu(const Shared & shared) : m_shared(shared) {}

    bool openList(std::string_view name, Rml::Element & button) override;
private:
    const Shared & m_shared;
};
}
