#pragma once

#include <optional>
#include <RmlUi/Core/CallbackTexture.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/Geometry.h>
#include "gpu/ui_renderer.h"
#include "logic/picture_place.h"

namespace desktop
{
/// <photo/>: the picture of the photo at any place of the element.
class PhotoElement final : public Rml::Element
{
public:
    RMLUI_RTTI_DeclareWithParent(PhotoElement, Rml::Element)

    using Rml::Element::Element;

    /// The textures stay the same objects for all pictures.
    void attach(const gpu::UiTexture & edited, const gpu::UiTexture & before);
    /// Relative to the element. Nothing is drawn without corners.
    void place(PictureOutline outline);
    /// The whole picture from the upper left corner of the element or in its middle, as large as possible. Nothing is drawn
    /// without a size.
    void fit(model::Size picture, bool is_centred = false);
    /// Averages this many points in each direction for a pixel, for a texture that is drawn much smaller than it is. The size
    /// of a pixel is a share of the texture.
    void average(int points, model::Point pixel);
    /// Left of this column is the photo before its edits. Nothing: the whole photo has its edits.
    void split(std::optional<int> column);
    Rml::Vector2f position();
protected:
    void OnRender() override;
    void OnResize() override;
    void OnPropertyChange(const Rml::PropertyIdSet & changed) override;
private:
    Rml::CallbackTexture m_edited;
    Rml::CallbackTexture m_before;
    std::optional<int> m_column;
    Rml::Geometry m_geometry;
    PictureOutline m_outline;
    std::optional<model::Size> m_fitted;
    bool m_is_centred = false;
    int m_points = 1;
    model::Point m_pixel;
    bool m_outdated = true;
};
}
