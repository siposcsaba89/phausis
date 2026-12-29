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
/// The shown photos in a row. It scrolls without changing the current one, and follows only as far as a new current one needs to be in
/// sight. Has elements only for those in sight.
class Filmstrip
{
public:
    /// The elements of the last one must be gone or belong to a document that ends.
    void attach(Rml::Element & strip);
    void detach() { m_strip = nullptr; }
    /// Before the elements are updated.
    void setHeight(float height);
    /// After the elements were updated. Without room or while it is hidden there are no photos in sight.
    void fit(const Gallery & gallery);
    /// The nearest first.
    const std::vector<int> & photos() const { return m_photos; }
    /// The function gives the store with the thumbnail of a photo, or null. True when the elements have to be updated again.
    bool show(const Gallery & gallery, const std::function<ThumbnailStore *(int photo)> & store_of);
    /// The photo at a place on the screen.
    std::optional<int> photoAt(const Gallery & gallery, float x) const;
    /// Puts the current photo into the middle the next time.
    void centre() { m_current = -1; }
    void press(float x);
    /// True when the strip has moved, like the next one.
    bool drag(const Gallery & gallery, float x);
    float cellWidth() const { return m_cell_width; }
    /// By pixels to the right. False at the end.
    bool scroll(const Gallery & gallery, float distance);
    void release() { m_pressed.reset(); }
    /// Since it was pressed the last time, so what follows is not a click.
    bool wasDragged() const { return m_was_dragged; }
    /// Null when it is not in sight.
    Rml::Element * elementOf(int photo) const;
private:
    struct Cell
    {
        Rml::Element * root = nullptr;
        ThumbnailElement * picture = nullptr;
        Rml::Element * marks = nullptr; /// as large as the picture, holds the stars and flags
        StarsElement * stars = nullptr;
        Rml::Element * number = nullptr;
        int group_count = 0;
        int photo = -1;
        int rating = 0;
        float left = 0.0f;
        Rml::Vector2f marks_place, marks_size;
        std::optional<gpu::ThumbnailAtlas::Place> shown;
        int shown_version = 0;
    };

    Cell createCell();
    void setWidth(Cell & cell);
    void hide(Cell & cell);
    bool placeMarks(Cell & cell, model::Size picture);

    Rml::Element * m_strip = nullptr;
    Rml::ElementPtr m_pattern;
    std::vector<Cell> m_cells; /// the photo at a position always has the same one while the number of cells stays
    std::vector<int> m_photos;
    float m_cell_width = 0.0f;
    float m_width = 0.0f;
    float m_height = 0.0f;
    Rml::Vector2f m_picture_place, m_picture_size; /// in a cell
    int middlePosition(const Gallery & gallery) const;
    void followCurrent(const Gallery & gallery);
    void keepInside(const Gallery & gallery);

    int m_around = 0; /// photos on each side of the middle
    std::optional<float> m_pressed; /// where the finger or the mouse was last
    bool m_was_dragged = false;
    int m_current = -1;
    double m_ahead = 0.0; /// how many photos the middle is after the current one
};
}
