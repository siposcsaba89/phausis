#pragma once

#include <vector>
#include <app/drawn_element.h>
#include <logic/gradient_tool.h>

namespace desktop
{
/// <gradients/>: the lines and handles of the gradient tool. The pointer goes through to the photo.
class GradientElement final : public DrawnElement
{
public:
    RMLUI_RTTI_DeclareWithParent(GradientElement, DrawnElement)

    using DrawnElement::DrawnElement;

    /// Relative to the element.
    void show(std::vector<GradientMark> marks);
protected:
    void build(Rml::Mesh & mesh) override;
private:
    std::vector<GradientMark> m_marks;
};
}
