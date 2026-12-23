#pragma once

#include <functional>
#include <map>
#include <optional>
#include <unordered_map>
#include <vector>
#include <RmlUi/Core/CallbackTexture.h>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/EventListener.h>
#include "app/stars_element.h"
#include "app/thumbnail_element.h"
#include "gpu/thumbnail_atlas.h"
#include "logic/gallery.h"
#include "logic/grid.h"
#include "logic/texts.h"

namespace desktop
{
enum class PhotoClick
{
    Select,
    Open, /// a double-click
    Toggle, /// with Ctrl, or on the check mark
    SelectTo, /// with Shift
    AddTo /// with Ctrl and Shift
};

/// The grid of the gallery. It has elements only for the visible rows and one around them, and textures for some more
/// rows, mostly ahead in the direction of scrolling. Both are used again.
class GalleryView final : private Rml::EventListener
{
public:
    static constexpr float SMALLEST_CELL = 140.0f; /// at 100 %
    static constexpr float LARGEST_CELL = 380.0f;

    struct Callbacks
    {
        std::function<void(int, PhotoClick)> on_click;
        std::function<void(int, int)> on_star; /// the photo and 1 to 5
    };

    /// The first child of .cells is the pattern for all cells.
    GalleryView(Rml::Element & viewport, gpu::ThumbnailAtlas & atlas, const Texts & texts, Callbacks callbacks);
    ~GalleryView() override;

    /// To the elements of another document. The thumbnails and the scroll position stay.
    void moveTo(Rml::Element & viewport);

    float cellWidth() const;
    void setCellWidth(float width);

    /// Brings the cells up to date and asks for thumbnails. Called after an update of the elements while the gallery is
    /// visible. True when the elements have to be updated again.
    bool sync(Gallery & gallery);
    /// The gallery is not visible now. It keeps its scroll position.
    void hide(Gallery & gallery);
    void scrollTo(int photo);
    /// Selects the photo there, or all the way to it.
    void move(Gallery & gallery, GridMove direction, bool extends = false);

    /// Visible photos that have neither a thumbnail nor a problem yet.
    int missing(const Gallery & gallery) const;
    int visible() const;
    /// The index of a photo, or -1.
    int photoAt(const Rml::Element * element) const;
    /// Null while the photo is not visible.
    Rml::Element * elementOf(int photo) const;
    size_t cells() const;
private:
    struct Slot
    {
        int version = 0;
        std::optional<gpu::ThumbnailAtlas::Place> place; /// empty when the photo cannot be shown
        model::Size size;
    };
    struct Cell
    {
        Rml::Element * root = nullptr;
        ThumbnailElement * picture = nullptr;
        Rml::ElementText * name = nullptr;
        Rml::ElementText * time = nullptr;
        StarsElement * stars = nullptr;
        int rating = 0;
        int position = -1;
        int photo = -1;
        std::optional<gpu::ThumbnailAtlas::Place> shown;
        int shown_version = 0;
    };

    void attach(Rml::Element & viewport);
    void detach();
    void ProcessEvent(Rml::Event & event) override;
    Grid fit(int count) const;
    float topPadding() const;
    void setTop(float top, bool smooth);
    /// The scroll position after a change of the grid or the order.
    float topAfterChange(const Gallery & gallery, const Grid & old_grid, float top) const;
    void dropSlots();
    void takeThumbnails(Gallery & gallery);
    void askForThumbnails(Gallery & gallery);
    void assignCells(const Gallery & gallery, CellRange range, bool replace_all);
    void refreshCell(Cell & cell, const Gallery & gallery);
    void place(const Cell & cell);
    Cell createCell();
    Rml::Texture texture(int page);

    Rml::Element * m_viewport = nullptr;
    Rml::Element * m_content = nullptr;
    Rml::ElementPtr m_pattern;
    gpu::ThumbnailAtlas & m_atlas;
    const Texts & m_texts;
    Callbacks m_callbacks;

    float m_cell_width = 208.0f;
    Grid m_grid;
    std::vector<Cell> m_cells;
    std::unordered_map<int, Slot> m_slots; /// by photo
    std::map<int, Rml::CallbackTexture> m_textures;
    std::vector<int> m_near; /// positions whose thumbnails are kept, the most important first
    CellRange m_visible;
    std::vector<int> m_visible_photos;

    uint64_t m_list = 0;
    uint64_t m_order_number = 0;
    uint64_t m_view_number = 0;
    float m_top = 0.0f;
    bool m_downwards = true;
    bool m_was_hidden = true;
    bool m_was_moved = false; /// to another document, while it was visible
    std::optional<int> m_scroll_to;
};
}
