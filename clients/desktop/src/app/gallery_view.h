#pragma once

#include <chrono>
#include <functional>
#include <optional>
#include <vector>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/EventListener.h>
#include <app/day_headings.h>
#include "app/stars_element.h"
#include "app/thumbnail_store.h"
#include "gpu/thumbnail_atlas.h"
#include "logic/gallery.h"
#include "logic/grid_sections.h"
#include "logic/texts.h"

namespace desktop
{
enum class PhotoClick
{
    Select,
    Open, /// a double-click
    Toggle, /// with Ctrl, or on the check mark
    SelectTo, /// with Shift
    AddTo, /// with Ctrl and Shift
    Group, /// on the number of a group
    Enlarge /// on the button for the large view
};

/// The buttons in the frame around an open group.
enum class GroupClick
{
    FindSharpest,
    SideBySide,
    TakeApart,
    Close
};

/// The grid of the gallery, with the subfolders above the photos and headings for days. It has elements only for the visible rows and one around
/// them, and textures for some more rows, mostly ahead in the direction of scrolling. Both are used again.
class GalleryView final : private Rml::EventListener
{
public:
    static constexpr float SMALLEST_CELL = 140.0f; /// at 100 %
    static constexpr float LARGEST_CELL = 380.0f;

    struct Callbacks
    {
        std::function<void(int, PhotoClick)> on_click;
        std::function<void(int, int)> on_star; /// the photo and 1 to 5
        std::function<void(int, PhotoClick)> on_tile; /// Select or Open
        std::function<void(const PhotoDay &, bool)> on_day; /// true with Ctrl, which adds the photos to the selected ones
        std::function<void(int, GroupClick)> on_group = {}; /// a photo of the group
    };

    /// The first child of .cells is the pattern for all cells, the second one that for the tiles, the third one that
    /// for the headings. A layout for fingers has a fourth one, for the frame around an open group.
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
    /// Selects the photo there, or all the way to it. Without that it can also go to a tile.
    void move(Gallery & gallery, GridMove direction, bool extends = false);

    void moveFrame(model::Point pointer);
    void endFrame(Gallery & gallery);
    /// False without a frame.
    bool cancelFrame(Gallery & gallery);
    bool isFrameScrolling() const;

    /// Scrolls to the current photo with the next frame, when it is not in sight.
    void showCursor() { m_scrolls_to_cursor = true; }
    /// Visible photos and pictures on tiles that have neither a thumbnail nor a problem yet.
    int missing(const Gallery & gallery) const;
    int visible() const;
    /// They stay while the gallery is not visible.
    ThumbnailStore & thumbnails() { return m_thumbnails; }
    /// The index of a photo, or -1.
    int photoAt(const Rml::Element * element) const;
    /// Null while the photo is not visible.
    Rml::Element * elementOf(int photo) const;
    Rml::Element * elementOfTile(int tile) const;
    size_t cells() const;
    const DayHeadings & headings() const { return m_headings; }
private:
    struct Element
    {
        Rml::Element * root = nullptr;
        int position = -1;
    };
    struct Cell : Element
    {
        ThumbnailElement * picture = nullptr;
        Rml::ElementText * name = nullptr;
        Rml::ElementText * time = nullptr;
        Rml::ElementText * folder = nullptr;
        Rml::ElementText * number = nullptr;
        Rml::ElementText * problem = nullptr;
        StarsElement * stars = nullptr;
        int rating = 0;
        int photo = -1;
        std::optional<gpu::ThumbnailAtlas::Place> shown;
        int shown_version = 0;
    };
    struct Tile : Element
    {
        std::vector<ThumbnailElement *> pictures;
        Rml::ElementText * name = nullptr;
        std::optional<std::vector<std::pair<int, gpu::ThumbnailAtlas::Place>>> shown;
    };

    /// What the document says about the grid, in dp.
    struct Look
    {
        float gap = 12.0f;
        float text_height = 58.0f;
        float folder_height = 17.0f; /// the line that tells where a photo is from
        float picture_ratio = 0.7f;
        float day_height = DayHeadings::HEIGHT;
        float frame_head = 0.0f;
        float frame_margin = 0.0f;
        bool is_dense = false; /// small days stand next to each other, and an open group has a frame
        bool hides_filters = false; /// while the user scrolls down
    };
    struct GroupFrame
    {
        Rml::Element * root = nullptr;
        Rml::Element * number = nullptr;
        int photo = -1;
    };
    struct Frame
    {
        model::Point start; /// in .cells
        model::Point pointer; /// in the window
        bool keeps_others = false;
        std::optional<Gallery::Selected> before; /// empty until the pointer has moved away from the start
        std::vector<int> photos;
        Rml::Element * root = nullptr;
        std::optional<std::chrono::steady_clock::time_point> scrolled_at;
        float rest = 0.0f; /// less than a pixel
    };

    void attach(Rml::Element & viewport);
    void showGroupFrames(const Gallery & gallery);
    void hideFilters(float top);
    void detach();
    void ProcessEvent(Rml::Event & event) override;
    void pressBetween(Rml::Event & event);
    model::Point onCells(model::Point pointer) const;
    void updateFrame(Gallery & gallery);
    void showFrame(model::Point end);
    void dropFrame();
    float frameSpeed() const;
    void scrollFrame();
    GridSections fit(const Gallery & gallery) const;
    /// Of the tile or photo with the cursor, or -1.
    int cursorOf(const Gallery & gallery) const;
    float topPadding() const;
    float headingHeight() const;
    void setTop(float top, bool smooth);
    /// The scroll position after a change of the grid or the order.
    float topAfterChange(const Gallery & gallery, const GridSections & old_grid, int old_tiles, float top) const;
    void dropSlots();
    void takeThumbnails(Gallery & gallery);
    void askForThumbnails(Gallery & gallery);
    /// Gives the elements of one kind their places in the range, and makes and removes some when needed.
    template <typename T>
    void assign(std::vector<T> & elements, CellRange range, bool replace_all, T (GalleryView::*create)());
    void refreshCell(Cell & cell, const Gallery & gallery);
    void refreshTile(Tile & tile, const Gallery & gallery);
    void place(const Element & element);
    Cell createCell();
    Tile createTile();

    Rml::Element * m_viewport = nullptr;
    Rml::Element * m_content = nullptr;
    Rml::ElementPtr m_pattern;
    Rml::ElementPtr m_tile_pattern;
    Rml::ElementPtr m_group_frame_pattern;
    std::vector<GroupFrame> m_group_frames;
    Look m_look;
    float m_filters_top = 0.0f;
    DayHeadings m_headings;
    ThumbnailStore m_thumbnails;
    const Texts & m_texts;
    Callbacks m_callbacks;

    float m_cell_width = 208.0f;
    GridSections m_grid;
    int m_tile_count = 0; /// the positions before the photos
    std::vector<Cell> m_cells;
    std::vector<Tile> m_tiles;
    std::vector<int> m_near; /// photos and pictures of tiles whose thumbnails are kept, the most important first
    CellRange m_visible;
    std::vector<int> m_visible_photos;
    std::vector<int> m_visible_pictures;

    std::optional<Frame> m_frame;

    uint64_t m_list = 0;
    uint64_t m_order_number = 0;
    uint64_t m_view_number = 0;
    uint64_t m_tiles_number = 0;
    float m_top = 0.0f;
    bool m_downwards = true;
    bool m_was_hidden = true;
    bool m_was_moved = false; /// to another document, while it was visible
    bool m_scrolls_to_cursor = false;
    bool m_is_second_click = false; /// RmlUi sends Click again after Dblclick
};
}
