#pragma once

#include <vector>
#include <app/drawn_element.h>
#include "logic/spot_tool.h"

namespace desktop
{
/// <spots/>: the circles of the spot tool. The pointer goes through to the photo.
class SpotElement final : public DrawnElement
{
public:
    RMLUI_RTTI_DeclareWithParent(SpotElement, DrawnElement)

    using DrawnElement::DrawnElement;

    /// Relative to the element.
    void show(std::vector<SpotMark> marks);
protected:
    void build(Rml::Mesh & mesh) override;
private:
    std::vector<SpotMark> m_marks;
};
}
