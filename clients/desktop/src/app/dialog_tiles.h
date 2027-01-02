#pragma once

#include <functional>
#include <optional>
#include <span>
#include <utility>
#include <vector>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementText.h>
#include <RmlUi/Core/EventListener.h>
#include "app/thumbnail_store.h"
#include "logic/dialog_content.h"
#include "logic/grid.h"

namespace desktop
{
/// The small pictures below the open rows of a DialogList. As in the gallery, only those that are seen and one row around
/// them have elements, which are used again.
class DialogTiles final : private Rml::EventListener
{
public:
    /// The tiles of one row.
    struct Block
    {
        size_t row = 0;
        float top = 0.0f; /// of the first tile in the list, in pixels
        Grid grid;
    };

    /// The first child of the element is the pattern for all tiles.
    DialogTiles(Rml::Element & content, gpu::ThumbnailAtlas & atlas);
    ~DialogTiles() override;

    /// How many tiles have room in this width.
    static Grid fit(size_t count, float width, float dp);
    /// The list must be the one the blocks were made for.
    void show(const DialogList & list, std::span<const Block> blocks, float top, float page);
    void add(size_t picture, std::optional<Thumbnail> thumbnail);
    void clear();
    /// Seen tiles without a picture that could still come.
    size_t missing() const;
private:
    using Place = std::pair<size_t, size_t>; /// the row and the tile
    struct Cell
    {
        Rml::Element * root = nullptr;
        ThumbnailElement * picture = nullptr;
        Rml::ElementText * name = nullptr;
        Rml::ElementText * mark = nullptr;
        Rml::ElementText * note = nullptr;
        std::optional<Place> place;
        DialogTile tile;
        std::optional<gpu::ThumbnailAtlas::Place> shown;
    };

    void ProcessEvent(Rml::Event & event) override;
    Cell createCell();
    void refresh(Cell & cell, DialogTile tile);

    Rml::Element & m_content;
    Rml::ElementPtr m_pattern;
    ThumbnailStore m_thumbnails;
    std::vector<Cell> m_cells;
    std::vector<size_t> m_wanted;
    std::function<void(size_t, size_t)> m_toggle;
    std::function<void(size_t, size_t)> m_toggle_to;
};
}
