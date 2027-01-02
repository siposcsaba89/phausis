#pragma once

#include <app/drawn_element.h>
#include "logic/view.h"

namespace desktop
{
/// <crop/>: the frame of the crop tool. Everything outside the frame is darkened.
class CropElement final : public DrawnElement
{
public:
    RMLUI_RTTI_DeclareWithParent(CropElement, DrawnElement)

    using DrawnElement::DrawnElement;

    /// Relative to the element.
    void show(const PixelRect & frame, bool with_grid);
protected:
    void build(Rml::Mesh & mesh) override;
    void OnResize() override;
private:
    PixelRect m_frame;
    bool m_with_grid = false;
};
}
