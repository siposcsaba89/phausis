#pragma once

#include <functional>
#include <optional>
#include <vector>
#include <RmlUi/Core/Element.h>
#include "app/stars_element.h"
#include "app/thumbnail_store.h"
#include "logic/gallery.h"

namespace desktop
{
/// The photos around the current one, which stays in the middle. Has elements only for those in sight.
class Filmstrip
{
public:
    /// The elements of the last one must be gone or belong to a document that ends.
    void attach(Rml::Element & strip);
    /// After the elements were updated. Without room or while it is hidden there are no photos in sight.
    void fit(const Gallery & gallery);
    /// The nearest first.
    const std::vector<int> & photos() const { return m_photos; }
    /// The function gives the store with the thumbnail of a photo, or null. True when the elements have to be updated again.
    bool show(const Gallery & gallery, const std::function<ThumbnailStore *(int photo)> & store_of);
    /// The photo at a place on the screen.
    std::optional<int> photoAt(const Gallery & gallery, float x) const;
    /// Null when it is not in sight.
    Rml::Element * elementOf(int photo) const;
private:
    struct Cell
    {
        Rml::Element * root = nullptr;
        ThumbnailElement * picture = nullptr;
        StarsElement * stars = nullptr;
        int photo = -1;
        int rating = 0;
        float left = 0.0f;
        std::optional<gpu::ThumbnailAtlas::Place> shown;
        int shown_version = 0;
    };

    Cell createCell();
    void hide(Cell & cell);

    Rml::Element * m_strip = nullptr;
    Rml::ElementPtr m_pattern;
    std::vector<Cell> m_cells; /// the photo at a position always has the same one while the number of cells stays
    std::vector<int> m_photos;
    float m_cell_width = 0.0f;
    float m_width = 0.0f;
    int m_around = 0; /// photos on each side of the current one
};
}
