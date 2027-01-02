#include "app/dialog_tiles.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/StringUtilities.h>

namespace desktop
{
namespace
{
constexpr float SMALLEST_TILE = 96.0f; /// dp
constexpr float GAP = 6.0f;
constexpr float TEXT_HEIGHT = 18.0f;
constexpr float PICTURE_RATIO = 0.667f;
constexpr int ROWS_AROUND = 1;
constexpr int ROWS_KEPT = 6; /// their pictures

Rml::ElementText * textIn(Rml::Element * parent)
{
    return rmlui_dynamic_cast<Rml::ElementText *>(parent->AppendChild(parent->GetOwnerDocument()->CreateTextNode("")));
}

void setPixels(Rml::Element & element, Rml::PropertyId property, float value)
{
    element.SetProperty(property, Rml::Property(value, Rml::Unit::PX));
}
}

DialogTiles::DialogTiles(Rml::Element & content, gpu::ThumbnailAtlas & atlas) :
    m_content(content), m_pattern(content.RemoveChild(content.GetFirstChild())), m_thumbnails(atlas)
{
    m_content.AddEventListener(Rml::EventId::Click, this);
}

DialogTiles::~DialogTiles()
{
    m_content.RemoveEventListener(Rml::EventId::Click, this);
}

Grid DialogTiles::fit(size_t count, float width, float dp)
{
    return Grid::fit(int(count), width, {.cell_width = std::round(SMALLEST_TILE * dp),
        .gap = std::round(GAP * dp),
        .picture_ratio = PICTURE_RATIO,
        .text_height = std::round(TEXT_HEIGHT * dp)});
}

void DialogTiles::show(const DialogList & list, std::span<const Block> blocks, float top, float page)
{
    m_toggle = list.toggle_tile;
    m_toggle_to = list.toggle_to_tile;
    std::map<Place, const Block *> places;
    std::vector<size_t> wanted;
    std::vector<int> kept;
    for (const Block & block : blocks)
    {
        const float start = top - block.top, row = block.grid.cell_height + block.grid.gap;
        const auto around = [&](int rows) {
            return block.grid.between(start - float(rows) * row, start + page + float(rows) * row);
        };
        const CellRange seen = around(0), cells = around(ROWS_AROUND), near_by = around(ROWS_KEPT);
        for (int i = near_by.first; i < near_by.last; ++i)
        {
            const size_t picture = list.tile(block.row, size_t(i)).picture;
            kept.push_back(int(picture));
            if (seen.contains(i) && !m_thumbnails.find(int(picture)))
                wanted.push_back(picture);
            if (cells.contains(i))
                places.emplace(Place(block.row, size_t(i)), &block);
        }
    }
    m_thumbnails.keepOnly(kept);

    std::vector<Cell *> free;
    std::map<Place, Cell *> used;
    for (Cell & cell : m_cells)
        if (cell.place && places.contains(*cell.place))
            used.emplace(*cell.place, &cell);
        else
            free.push_back(&cell);
    const size_t missing_cells = places.size() - used.size();
    if (missing_cells > free.size())
    {
        const size_t count = missing_cells - free.size();
        for (size_t i = 0; i < count; ++i)
            m_cells.push_back(createCell());
        return show(list, blocks, top, page);
    }
    for (const auto & [place, block] : places)
    {
        Cell * cell = nullptr;
        if (const auto known = used.find(place); known != used.end())
            cell = known->second;
        else
        {
            cell = free.back();
            free.pop_back();
            cell->place = place;
            cell->root->SetProperty(Rml::PropertyId::Visibility, Rml::Property(Rml::Style::Visibility::Visible));
        }
        const model::Point origin = block->grid.origin(int(place.second));
        setPixels(*cell->root, Rml::PropertyId::Left, origin.x);
        setPixels(*cell->root, Rml::PropertyId::Top, block->top + origin.y);
        setPixels(*cell->root, Rml::PropertyId::Width, block->grid.cell_width);
        setPixels(*cell->root, Rml::PropertyId::Height, block->grid.cell_height);
        refresh(*cell, list.tile(place.first, place.second));
    }
    for (Cell * cell : free)
        if (cell->place)
        {
            cell->place.reset();
            cell->root->SetProperty(Rml::PropertyId::Visibility, Rml::Property(Rml::Style::Visibility::Hidden));
            setPixels(*cell->root, Rml::PropertyId::Top, 0.0f);
        }

    if (wanted != m_wanted)
    {
        m_wanted = std::move(wanted);
        if (list.want)
            list.want(m_wanted);
    }
}

void DialogTiles::refresh(Cell & cell, DialogTile tile)
{
    const bool is_other = cell.tile.picture != tile.picture;
    if (cell.tile != tile)
    {
        cell.tile = std::move(tile);
        cell.name->SetText(Rml::StringUtilities::EncodeRml(cell.tile.name));
        cell.mark->SetText(Rml::StringUtilities::EncodeRml(cell.tile.mark));
        cell.note->SetText(Rml::StringUtilities::EncodeRml(cell.tile.note));
        cell.root->SetClass("marked", !cell.tile.mark.empty());
        cell.root->SetClass("noted", !cell.tile.note.empty());
        cell.root->SetClass("on", cell.tile.is_on);
    }
    const ThumbnailStore::Slot * slot = m_thumbnails.find(int(cell.tile.picture));
    const std::optional<gpu::ThumbnailAtlas::Place> place = slot ? slot->place : std::nullopt;
    cell.root->SetClass("empty", slot && !place);
    if (!place)
        cell.picture->clear();
    else if (is_other || cell.shown != place)
        m_thumbnails.show(*cell.picture, *slot);
    cell.shown = place;
}

void DialogTiles::add(size_t picture, std::optional<Thumbnail> thumbnail)
{
    if (std::ranges::contains(m_wanted, picture))
        m_thumbnails.put(int(picture), 0, std::move(thumbnail));
}

void DialogTiles::clear()
{
    for (const Cell & cell : m_cells)
        m_content.RemoveChild(cell.root);
    m_cells.clear();
    m_wanted.clear();
    m_thumbnails.clear();
    m_toggle = nullptr;
    m_toggle_to = nullptr;
}

size_t DialogTiles::missing() const
{
    return m_wanted.size();
}

DialogTiles::Cell DialogTiles::createCell()
{
    Cell cell;
    cell.root = m_content.AppendChild(m_pattern->Clone());
    cell.picture = rmlui_dynamic_cast<ThumbnailElement *>(cell.root->QuerySelector("thumbnail"));
    cell.name = textIn(cell.root->QuerySelector(".name"));
    cell.mark = textIn(cell.root->QuerySelector(".tile-mark"));
    cell.note = textIn(cell.root->QuerySelector(".tile-note"));
    return cell;
}

void DialogTiles::ProcessEvent(Rml::Event & event)
{
    for (const Rml::Element * element = event.GetTargetElement(); element && element != &m_content; element = element->GetParentNode())
        if (const auto cell = std::ranges::find(m_cells, element, &Cell::root); cell != m_cells.end())
        {
            const auto & toggle = m_toggle_to && event.GetParameter("shift_key", 0) != 0 ? m_toggle_to : m_toggle;
            if (cell->place && cell->tile.note.empty() && toggle)
                toggle(cell->place->first, cell->place->second);
            return;
        }
}
}
