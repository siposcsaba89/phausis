#include "app/gallery_view.h"

#include <algorithm>
#include <cmath>
#include <ranges>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/StringUtilities.h>
#include <model/append.h>
#include "logic/folder_tree.h"
#include <logic/messages.h>

namespace desktop
{
namespace
{
constexpr float TILE_RATIO = 0.6f;
constexpr float TILE_TEXT_HEIGHT = 40.0f;
/// The bar for the selected photos gives up these parts of the footer when the gallery is narrower, in dp.
constexpr float WITH_SORTING = 1160.0f;
constexpr float WITH_LABELS = 960.0f;
constexpr float WITH_SIZE = 620.0f;
constexpr float WITH_CHOOSING = 400.0f; /// in the filter bar
constexpr float SMALLEST_FRAME = 4.0f; /// dp
constexpr float SCROLL_EDGE = 28.0f; /// dp
constexpr float SCROLL_SPEED = 0.6f; /// dp in a millisecond at the edge itself
constexpr float FASTEST = 5.0f; /// times SCROLL_SPEED
constexpr float LONGEST_STEP = 50.0f; /// milliseconds
constexpr float FILTERS_STAY = 80.0f; /// dp from the top
constexpr float FILTERS_MOVE = 6.0f; /// dp that the user must scroll
constexpr std::pair<const char *, GroupClick> GROUP_BUTTONS[] = {{"find-sharpest", GroupClick::FindSharpest},
    {"beside", GroupClick::SideBySide}, {"take-apart", GroupClick::TakeApart}, {"close-group", GroupClick::Close}};
constexpr int ROWS_AROUND = 1;
constexpr int ROWS_AHEAD = 8;
constexpr int ROWS_BEHIND = 3;
/// Each frame copies at most this many pictures, so scrolling stays smooth.
constexpr size_t MOST_IN_FRAME = 16;

Rml::ElementText * textIn(Rml::Element * parent)
{
    return rmlui_dynamic_cast<Rml::ElementText *>(parent->AppendChild(parent->GetOwnerDocument()->CreateTextNode("")));
}

void setPixels(Rml::Element & element, Rml::PropertyId property, float value)
{
    element.SetProperty(property, Rml::Property(value, Rml::Unit::PX));
}

std::vector<GridStretch> stretchesOf(const Gallery & gallery)
{
    std::vector<GridStretch> stretches;
    const auto add = [&](int first, int count, bool is_day) {
        const PhotoGroup * last = nullptr;
        for (int i = first; i < first + count; ++i)
        {
            const PhotoGroup * group = gallery.groupOf(gallery.entries()[size_t(i)]);
            if (group && !group->is_open)
                group = nullptr;
            if (i == first || group != last)
                stretches.push_back({.starts_day = is_day && i == first, .is_framed = group != nullptr});
            ++stretches.back().count;
            last = group;
        }
    };
    for (const PhotoDay & day : gallery.days())
        add(day.first, day.count, true);
    if (gallery.days().empty())
        add(0, int(gallery.entries().size()), false);
    return stretches;
}

int versionOf(const Gallery & gallery, int photo)
{
    return photo < 0 ? 0 : gallery.photos()[size_t(photo)].version;
}
}

GalleryView::GalleryView(Rml::Element & viewport, gpu::ThumbnailAtlas & atlas, const Texts & texts,
    Callbacks callbacks) :
    m_headings(texts),
    m_thumbnails(atlas),
    m_texts(texts),
    m_callbacks(std::move(callbacks))
{
    attach(viewport);
}

GalleryView::~GalleryView()
{
    detach();
}

void GalleryView::attach(Rml::Element & viewport)
{
    m_viewport = &viewport;
    m_content = viewport.QuerySelector(".cells");
    m_pattern = m_content->RemoveChild(m_content->GetFirstChild());
    m_tile_pattern = m_content->RemoveChild(m_content->GetFirstChild());
    m_headings.attach(*m_content);
    const Look usual;
    const auto number = [&](const char * name, float otherwise) { return viewport.GetAttribute<float>(name, otherwise); };
    m_look = {.gap = number("cell_gap", usual.gap),
        .text_height = number("cell_text", usual.text_height),
        .folder_height = number("cell_folder", usual.folder_height),
        .picture_ratio = number("cell_ratio", usual.picture_ratio),
        .day_height = number("day_height", usual.day_height),
        .frame_head = number("frame_head", usual.frame_head),
        .frame_margin = number("frame_margin", usual.frame_margin),
        .is_dense = viewport.HasAttribute("dense"),
        .hides_filters = viewport.HasAttribute("hides_filters")};
    m_group_frame_pattern = m_look.is_dense ? m_content->RemoveChild(m_content->GetFirstChild()) : nullptr;
    for (const Rml::EventId event : {Rml::EventId::Click, Rml::EventId::Dblclick, Rml::EventId::Mousedown})
        m_viewport->AddEventListener(event, this);
}

void GalleryView::detach()
{
    dropFrame();
    for (const Rml::EventId event : {Rml::EventId::Click, Rml::EventId::Dblclick, Rml::EventId::Mousedown})
        m_viewport->RemoveEventListener(event, this);
    for (const Cell & cell : m_cells)
        m_content->RemoveChild(cell.root);
    for (const Tile & tile : m_tiles)
        m_content->RemoveChild(tile.root);
    m_cells.clear();
    m_tiles.clear();
    for (const GroupFrame & frame : m_group_frames)
        m_content->RemoveChild(frame.root);
    m_group_frames.clear();
    m_headings.detach();
}

void GalleryView::moveTo(Rml::Element & viewport)
{
    detach();
    attach(viewport);
    m_was_moved = !std::exchange(m_was_hidden, true);
}

float GalleryView::cellWidth() const
{
    return m_cell_width;
}

void GalleryView::setCellWidth(float width)
{
    m_cell_width = std::clamp(width, SMALLEST_CELL, LARGEST_CELL);
}

GridSections GalleryView::fit(const Gallery & gallery) const
{
    const float dp = Rml::ElementUtilities::GetDensityIndependentPixelRatio(m_viewport);
    const float width = m_content->GetBox().GetSize().x;
    const bool with_folder = gallery.showsAll() || gallery.hasSubfolders();
    GridStyle style{.cell_width = std::round(m_cell_width * dp),
        .gap = std::round(m_look.gap * dp),
        .picture_ratio = m_look.picture_ratio,
        .text_height = std::round((m_look.text_height + (with_folder ? m_look.folder_height : 0.0f)) * dp),
        .is_nearest = m_look.is_dense};
    GridStyle tiles = style;
    tiles.picture_ratio = TILE_RATIO;
    tiles.text_height = std::round(TILE_TEXT_HEIGHT * dp);
    std::vector<GridBlock> blocks{Grid::fit(int(gallery.tiles().size()), width, tiles)};
    if (m_look.is_dense)
    {
        model::append(blocks, denseBlocks(stretchesOf(gallery), width, style, headingHeight(),
            {std::round(m_look.frame_head * dp), std::round(m_look.frame_margin * dp)}));
        return {blocks, style.gap};
    }
    for (const PhotoDay & day : gallery.days())
        blocks.push_back({Grid::fit(day.count, width, style), headingHeight()});
    if (gallery.days().empty())
        blocks.push_back(Grid::fit(int(gallery.entries().size()), width, style));
    return {blocks, style.gap};
}

int GalleryView::cursorOf(const Gallery & gallery) const
{
    if (gallery.currentTile() >= 0)
        return gallery.currentTile();
    const int photo = gallery.positionOf(gallery.current());
    return photo < 0 ? -1 : int(gallery.tiles().size()) + photo;
}

float GalleryView::topPadding() const
{
    return m_viewport->GetBox().GetEdge(Rml::BoxArea::Padding, Rml::BoxEdge::Top);
}

float GalleryView::headingHeight() const
{
    return std::round(m_look.day_height * Rml::ElementUtilities::GetDensityIndependentPixelRatio(m_viewport));
}

void GalleryView::setTop(float top, bool smooth)
{
    m_viewport->ScrollTo({0.0f, std::max(0.0f, top)}, smooth ? Rml::ScrollBehavior::Smooth : Rml::ScrollBehavior::Instant);
}

float GalleryView::topAfterChange(const Gallery & gallery, const GridSections & old_grid, int old_tiles, float top) const
{
    const float page = m_viewport->GetClientHeight();
    const int selected = cursorOf(gallery);
    const auto centred = [&](int position) {
        return m_grid.origin(position).y + topPadding() - (page - m_grid.gridOf(position).cell_height) * 0.5f;
    };
    if (m_view_number != gallery.viewNumber())
        return selected >= 0 ? centred(selected) : 0.0f;
    if (top <= 0.0f || m_visible_photos.empty())
        return top;
    auto anchor = std::ranges::find(m_visible_photos, gallery.current());
    if (anchor == m_visible_photos.end())
        anchor = std::ranges::find_if(m_visible_photos, [&](int photo) { return gallery.positionOf(photo) >= 0; });
    if (anchor == m_visible_photos.end())
        return top;
    const int old = int(anchor - m_visible_photos.begin()) + std::max(m_visible.first, old_tiles);
    return top + m_grid.origin(m_tile_count + gallery.positionOf(*anchor)).y - old_grid.origin(old).y;
}

bool GalleryView::sync(Gallery & gallery)
{
    const float page = m_viewport->GetClientHeight();
    if (page <= 0.0f)
        return false;
    if (std::exchange(m_list, gallery.listNumber()) != gallery.listNumber())
    {
        dropSlots();
        dropFrame();
    }

    const GridSections grid = fit(gallery);
    const bool new_grid = !(grid == m_grid);
    const bool new_order = m_order_number != gallery.orderNumber() || m_tiles_number != gallery.tilesNumber();
    const int cursor = cursorOf(gallery);
    bool new_size = false;
    float top = m_was_hidden ? m_top : m_viewport->GetScrollTop();
    if (new_grid || new_order || m_was_hidden)
    {
        const GridSections old_grid = std::exchange(m_grid, grid);
        const int old_tiles = std::exchange(m_tile_count, int(gallery.tiles().size()));
        setPixels(*m_content, Rml::PropertyId::Height, m_grid.height());
        m_viewport->GetOwnerDocument()->UpdateDocument();
        top = topAfterChange(gallery, old_grid, old_tiles, top);
        setTop(top, false);
        top = m_viewport->GetScrollTop();
        new_size = m_grid.count() > 0 && old_grid.count() > 0 && (m_grid.gridOf(0).columns != old_grid.gridOf(0).columns ||
            m_grid.gridOf(0).cell_width != old_grid.gridOf(0).cell_width);
        if (cursor >= 0 && ((m_was_hidden && !m_was_moved) || (new_size && gallery.currentTile() < 0 &&
            std::ranges::contains(m_visible_photos, gallery.current()))))
            m_scrolls_to_cursor = true;
    }
    if (const int position = m_scrolls_to_cursor ? cursor : -1; position >= 0)
    {
        const float wanted = m_grid.topToShow(position, top, page - 2.0f * topPadding());
        if (std::abs(wanted - top) >= 1.0f)
        {
            const bool near_by = !m_was_hidden && !new_size && std::abs(wanted - top) < page * 1.5f;
            setTop(wanted, near_by);
            top = m_viewport->GetScrollTop();
        }
    }
    m_scrolls_to_cursor = false;
    if (m_frame)
    {
        scrollFrame();
        top = m_viewport->GetScrollTop();
    }
    if (top != m_top)
        m_downwards = top > m_top;
    m_top = top;
    m_order_number = gallery.orderNumber();
    m_tiles_number = gallery.tilesNumber();
    if (!gallery.photos().empty() || !gallery.isListing())
        m_view_number = gallery.viewNumber();
    updateFrame(gallery);

    m_viewport->SetClass("several", gallery.selectedCount() > 1);
    m_viewport->SetClass("with-folders", gallery.showsAll() || gallery.hasSubfolders());
    const float width = m_viewport->GetOffsetWidth() / Rml::ElementUtilities::GetDensityIndependentPixelRatio(m_viewport);
    Rml::Element & photos = *m_viewport->GetParentNode();
    photos.SetClass("narrow", width < WITH_SORTING);
    photos.SetClass("narrower", width < WITH_LABELS);
    photos.SetClass("narrowest", width < WITH_SIZE);
    photos.SetClass("without-choosing", width < WITH_CHOOSING);
    m_viewport->SetClass("fits", m_viewport->GetScrollHeight() <= page + 0.5f);

    const float start = m_top - topPadding();
    m_visible = m_grid.between(start, start + page);
    const auto pictures_at = [&](const auto & positions) {
        std::vector<int> pictures;
        for (const int position : positions)
            if (position < m_tile_count)
                model::append(pictures, gallery.tiles()[size_t(position)].pictures);
            else
                pictures.push_back(gallery.entries()[size_t(position - m_tile_count)]);
        return pictures;
    };
    m_visible_photos = pictures_at(std::views::iota(std::max(m_visible.first, m_tile_count), std::max(m_visible.last, m_tile_count)));
    m_visible_pictures = pictures_at(std::views::iota(std::min(m_visible.first, m_tile_count), std::min(m_visible.last, m_tile_count)));
    m_near = pictures_at(m_grid.toLoad(start, page, m_downwards, ROWS_AHEAD, ROWS_BEHIND));

    takeThumbnails(gallery);
    askForThumbnails(gallery);
    if (m_grid.count() > 0)
    {
        const Grid & grid_there = m_grid.gridOf(std::min(m_visible.first, m_grid.count() - 1));
        const float around = ROWS_AROUND * (grid_there.cell_height + grid_there.gap);
        const CellRange range = m_grid.between(start - around, start + page + around);
        const bool replace_all = new_grid || new_order || m_was_hidden;
        assign(m_tiles, {std::min(range.first, m_tile_count), std::min(range.last, m_tile_count)}, replace_all, &GalleryView::createTile);
        assign(m_cells, {std::max(range.first, m_tile_count), std::max(range.last, m_tile_count)}, replace_all, &GalleryView::createCell);
    }
    else
    {
        assign(m_tiles, {}, false, &GalleryView::createTile);
        assign(m_cells, {}, false, &GalleryView::createCell);
    }
    if (m_look.is_dense)
        m_headings.useOwnWidths([&gallery](const PhotoDay & day) { return gallery.isDaySelected(day); });
    m_headings.show(gallery.days(), m_grid, m_tile_count, headingHeight(), start, start + page);
    for (Tile & tile : m_tiles)
        if (tile.position >= 0)
            refreshTile(tile, gallery);
    for (Cell & cell : m_cells)
        if (cell.position >= 0)
            refreshCell(cell, gallery);
    showGroupFrames(gallery);
    hideFilters(m_top);
    m_was_hidden = false;
    m_was_moved = false;
    return true;
}

void GalleryView::showGroupFrames(const Gallery & gallery)
{
    if (!m_look.is_dense)
        return;
    const float dp = Rml::ElementUtilities::GetDensityIndependentPixelRatio(m_viewport);
    const float head = std::round(m_look.frame_head * dp), margin = std::round(m_look.frame_margin * dp);
    std::vector<const PhotoGroup *> open;
    for (const Cell & cell : m_cells)
        if (const PhotoGroup * group = cell.position >= 0 ? gallery.groupOf(cell.photo) : nullptr;
            group && group->is_open && !std::ranges::contains(open, group))
            open.push_back(group);
    size_t used = 0;
    for (const PhotoGroup * group : open)
    {
        if (used == m_group_frames.size())
        {
            Rml::Element * root = m_content->InsertBefore(m_group_frame_pattern->Clone(), m_content->GetFirstChild());
            m_group_frames.push_back({.root = root, .number = root->QuerySelector(".number")});
        }
        GroupFrame & frame = m_group_frames[used++];
        const int first = m_tile_count + gallery.positionOf(group->photos.front());
        const int last = m_tile_count + gallery.positionOf(group->photos.back()); // perhaps on the next day
        const float top = m_grid.origin(first).y - head;
        setPixels(*frame.root, Rml::PropertyId::Top, top);
        setPixels(*frame.root, Rml::PropertyId::Height, m_grid.origin(last).y + m_grid.gridOf(last).cell_height - top + margin);
        frame.root->SetProperty(Rml::PropertyId::Visibility, Rml::Property(Rml::Style::Visibility::Visible));
        if (std::exchange(frame.photo, group->photos.front()) != group->photos.front())
            frame.number->SetInnerRML(m_texts.counted("gallery.count", group->photos.size()));
    }
    for (; used < m_group_frames.size(); ++used)
    {
        m_group_frames[used].photo = -1;
        m_group_frames[used].root->SetProperty(Rml::PropertyId::Visibility, Rml::Property(Rml::Style::Visibility::Hidden));
    }
}

void GalleryView::hideFilters(float top)
{
    if (!m_look.hides_filters)
        return;
    const float dp = Rml::ElementUtilities::GetDensityIndependentPixelRatio(m_viewport);
    const float change = top - m_filters_top;
    if (std::abs(change) < FILTERS_MOVE * dp && top > 0.0f)
        return;
    m_filters_top = top;
    m_viewport->GetParentNode()->SetClass("scrolled-down", change > 0.0f && top > FILTERS_STAY * dp);
}

void GalleryView::hide(Gallery & gallery)
{
    if (m_was_hidden)
        return;
    m_was_hidden = true;
    dropFrame();
    gallery.want({});
}

void GalleryView::move(Gallery & gallery, GridMove direction, bool extends)
{
    const int tiles = int(gallery.tiles().size());
    int position = cursorOf(gallery);
    extends &= position >= tiles;
    if (position < 0 && direction != GridMove::First && direction != GridMove::Last)
        position = m_visible.first < m_visible.last ? m_visible.first : -1;
    else
        position = m_grid.move(position, direction, m_viewport->GetClientHeight());
    if (extends)
        position = std::max(position, tiles);
    if (position < 0 || position >= tiles + int(gallery.entries().size()))
        return;
    if (position < tiles)
        gallery.visitTile(position);
    else if (const int photo = gallery.entries()[size_t(position - tiles)]; extends)
        gallery.selectTo(photo, false);
    else
        gallery.select(photo);
    m_scrolls_to_cursor = true;
}

void GalleryView::dropSlots()
{
    m_thumbnails.clear();
    for (Cell & cell : m_cells)
        cell.photo = -1;
    for (Tile & tile : m_tiles)
        tile.shown.reset();
}

void GalleryView::takeThumbnails(Gallery & gallery)
{
    for (ThumbnailResult & result : gallery.takeThumbnails(MOST_IN_FRAME))
        if (std::ranges::contains(m_near, result.id.photo))
            m_thumbnails.put(result.id, std::move(result.thumbnail));
}

void GalleryView::askForThumbnails(Gallery & gallery)
{
    m_thumbnails.keepOnly(m_near);
    std::vector<int> wanted;
    for (const int photo : m_near)
    {
        const ThumbnailStore::Slot * slot = m_thumbnails.find(photo);
        if (!slot || slot->version != versionOf(gallery, photo))
            wanted.push_back(photo);
    }
    gallery.want(std::move(wanted));
}

template <typename T>
void GalleryView::assign(std::vector<T> & elements, CellRange range, bool replace_all, T (GalleryView::*create)())
{
    std::vector<bool> covered(size_t(range.last - range.first));
    std::vector<size_t> free;
    for (size_t i = 0; i < elements.size(); ++i)
    {
        const T & cell = elements[i];
        if (range.contains(cell.position))
        {
            covered[size_t(cell.position - range.first)] = true;
            if (replace_all)
                place(cell);
        }
        else
            free.push_back(i);
    }
    for (int position = range.first; position < range.last; ++position)
    {
        if (covered[size_t(position - range.first)])
            continue;
        if (free.empty())
        {
            elements.push_back((this->*create)());
            free.push_back(elements.size() - 1);
        }
        T & cell = elements[free.back()];
        free.pop_back();
        cell.position = position;
        cell.root->SetProperty(Rml::PropertyId::Visibility, Rml::Property(Rml::Style::Visibility::Visible));
        place(cell);
    }
    for (const size_t i : free)
        if (std::exchange(elements[i].position, -1) >= 0)
            elements[i].root->SetProperty(Rml::PropertyId::Visibility, Rml::Property(Rml::Style::Visibility::Hidden));

    size_t most = size_t(range.last - range.first);
    if (most > 0)
    {
        const Grid & grid = m_grid.gridOf(range.first);
        const size_t rows = size_t(m_viewport->GetClientHeight() / (grid.cell_height + grid.gap)) + 2 * ROWS_AROUND + 2;
        most = std::max(most, rows * size_t(grid.columns)) + 2 * size_t(grid.columns);
    }
    while (elements.size() > most)
    {
        const auto spare = std::ranges::find(elements, -1, &T::position);
        m_content->RemoveChild(spare->root);
        elements.erase(spare);
    }
}

void GalleryView::refreshCell(Cell & cell, const Gallery & gallery)
{
    const int index = gallery.entries()[size_t(cell.position - m_tile_count)];
    const GalleryPhoto & photo = gallery.photos()[size_t(index)];
    const bool other_photo = std::exchange(cell.photo, index) != index;
    if (const std::string name = Rml::StringUtilities::EncodeRml(photo.name); cell.name->GetText() != name)
        cell.name->SetText(name);
    if (const std::string time = photo.capture_time ? m_texts.date(*photo.capture_time) : std::string();
        cell.time->GetText() != time)
        cell.time->SetText(time);
    if (const std::string folder = gallery.showsAll() || gallery.hasSubfolders() ?
            Rml::StringUtilities::EncodeRml(folderLabel(photo.stamp.path.parent_path())) : std::string();
        cell.folder->GetText() != folder)
        cell.folder->SetText(folder);
    cell.root->SetClass("current", index == gallery.current());
    cell.root->SetClass("selected", gallery.isSelected(index));
    const PhotoGroup * group = gallery.groupOf(index);
    cell.root->SetClass("closed-group", group && !group->is_open);
    cell.root->SetClass("open-group", group && group->is_open);
    cell.root->SetClass("sharpest", gallery.isSharpest(index));
    cell.root->SetClass("group-start", group && group->photos.front() == index);
    if (const std::string number = group ? m_texts.count(group->photos.size()) : std::string(); cell.number->GetText() != number)
        cell.number->SetText(number);
    cell.root->SetClass("edited", photo.is_edited);
    cell.root->SetClass("with-jpeg", photo.has_jpeg);
    cell.root->SetClass("jpeg", photo.isJpeg());
    cell.root->SetClass("rated", photo.mark.rating > 0);
    cell.root->SetClass("picked", photo.mark.flag == core::Flag::Picked);
    cell.root->SetClass("rejected", photo.mark.flag == core::Flag::Rejected);
    if (std::exchange(cell.rating, photo.mark.rating) != photo.mark.rating)
        cell.stars->SetAttribute("rating", photo.mark.rating);

    const ThumbnailStore::Slot * slot = m_thumbnails.find(index);
    const std::optional<gpu::ThumbnailAtlas::Place> place = slot ? slot->place : std::nullopt;
    cell.root->SetClass("loaded", place.has_value());
    cell.root->SetClass("unreadable", slot && !place && !photo.is_arriving);
    if (slot && slot->problem)
        if (const std::string problem = m_texts(whyWithoutPicture(*slot->problem)); cell.problem->GetText() != problem)
            cell.problem->SetText(problem);
    if (!place)
        cell.picture->clear();
    else if (other_photo || cell.shown != place || cell.shown_version != slot->version)
        m_thumbnails.show(*cell.picture, *slot);
    cell.shown = place;
    cell.shown_version = slot ? slot->version : 0;
}

void GalleryView::refreshTile(Tile & tile, const Gallery & gallery)
{
    const FolderTile & folder = gallery.tiles()[size_t(tile.position)];
    if (const std::string name = Rml::StringUtilities::EncodeRml(folder.name); tile.name->GetText() != name)
        tile.name->SetText(name);
    tile.root->SetClass("current", tile.position == gallery.currentTile());
    std::vector<std::pair<int, gpu::ThumbnailAtlas::Place>> loaded;
    for (const int picture : folder.pictures)
        if (const ThumbnailStore::Slot * slot = m_thumbnails.find(picture); slot && slot->place)
            loaded.push_back({picture, *slot->place});
    if (tile.shown == loaded)
        return;
    tile.root->SetClass("plain", loaded.empty());
    tile.root->SetClass("one", loaded.size() == 1);
    for (size_t i = 0; i < tile.pictures.size(); ++i)
        if (i < loaded.size())
            m_thumbnails.show(*tile.pictures[i], *m_thumbnails.find(loaded[i].first));
        else
            tile.pictures[i]->clear();
    tile.shown = std::move(loaded);
}

void GalleryView::place(const Element & cell)
{
    const model::Point origin = m_grid.origin(cell.position);
    const Grid & grid = m_grid.gridOf(cell.position);
    setPixels(*cell.root, Rml::PropertyId::Left, origin.x);
    setPixels(*cell.root, Rml::PropertyId::Top, origin.y);
    setPixels(*cell.root, Rml::PropertyId::Width, grid.cell_width);
    setPixels(*cell.root, Rml::PropertyId::Height, grid.cell_height);
}

GalleryView::Cell GalleryView::createCell()
{
    Cell cell;
    cell.root = m_content->AppendChild(m_pattern->Clone());
    cell.picture = rmlui_dynamic_cast<ThumbnailElement *>(cell.root->QuerySelector("thumbnail"));
    cell.name = textIn(cell.root->QuerySelector(".name"));
    cell.time = textIn(cell.root->QuerySelector(".time"));
    cell.folder = textIn(cell.root->QuerySelector(".from"));
    cell.problem = textIn(cell.root->QuerySelector(".broken p"));
    cell.number = textIn(cell.root->QuerySelector(".group .number"));
    cell.stars = rmlui_dynamic_cast<StarsElement *>(cell.root->QuerySelector("stars"));
    return cell;
}

GalleryView::Tile GalleryView::createTile()
{
    Tile tile;
    tile.root = m_content->AppendChild(m_tile_pattern->Clone());
    tile.root->SetClass("plain", true);
    Rml::ElementList pictures;
    tile.root->QuerySelectorAll(pictures, "thumbnail");
    for (Rml::Element * picture : pictures)
        tile.pictures.push_back(rmlui_dynamic_cast<ThumbnailElement *>(picture));
    tile.name = textIn(tile.root->QuerySelector(".name"));
    return tile;
}

int GalleryView::missing(const Gallery & gallery) const
{
    const auto is_missing = [&](int photo) {
        const ThumbnailStore::Slot * slot = m_thumbnails.find(photo);
        return !slot || slot->version != versionOf(gallery, photo);
    };
    return int(std::ranges::count_if(m_visible_photos, is_missing) + std::ranges::count_if(m_visible_pictures, is_missing));
}

int GalleryView::visible() const
{
    return int(m_visible_photos.size());
}

int GalleryView::photoAt(const Rml::Element * element) const
{
    for (; element && element != m_viewport; element = element->GetParentNode())
        if (const auto cell = std::ranges::find(m_cells, element, &Cell::root); cell != m_cells.end())
            return cell->photo;
    return -1;
}

Rml::Element * GalleryView::elementOf(int photo) const
{
    const auto cell = std::ranges::find_if(m_cells, [&](const Cell & other) {
        return photo >= 0 && other.position >= 0 && other.photo == photo;
    });
    return cell != m_cells.end() ? cell->root : nullptr;
}

Rml::Element * GalleryView::elementOfTile(int tile) const
{
    const auto found = tile < 0 ? m_tiles.end() : std::ranges::find(m_tiles, tile, &Tile::position);
    return found != m_tiles.end() ? found->root : nullptr;
}

size_t GalleryView::cells() const
{
    return m_cells.size();
}

model::Point GalleryView::onCells(model::Point pointer) const
{
    const Rml::Vector2f corner = m_content->GetAbsoluteOffset(Rml::BoxArea::Content);
    return {pointer.x - corner.x, pointer.y - corner.y};
}

void GalleryView::pressBetween(Rml::Event & event)
{
    const Rml::Element * target = event.GetTargetElement();
    if (m_look.is_dense || (target != m_viewport && target != m_content) || event.GetParameter("button", 0) != 0)
        return;
    const model::Point pointer{event.GetParameter("mouse_x", 0.0f), event.GetParameter("mouse_y", 0.0f)};
    dropFrame();
    m_frame = Frame{.start = onCells(pointer),
        .pointer = pointer,
        .keeps_others = event.GetParameter("ctrl_key", 0) != 0 || event.GetParameter("shift_key", 0) != 0};
}

void GalleryView::moveFrame(model::Point pointer)
{
    if (m_frame)
        m_frame->pointer = pointer;
}

void GalleryView::updateFrame(Gallery & gallery)
{
    if (!m_frame)
        return;
    const model::Point end = onCells(m_frame->pointer), start = m_frame->start;
    const bool is_new = !m_frame->before;
    if (is_new)
    {
        const float dp = Rml::ElementUtilities::GetDensityIndependentPixelRatio(m_viewport);
        if (std::hypot(end.x - start.x, end.y - start.y) <= SMALLEST_FRAME * dp)
            return;
        m_frame->before = gallery.selected();
        m_frame->root = m_content->AppendChild(m_viewport->GetOwnerDocument()->CreateElement("div"));
        m_frame->root->SetClass("drag-frame", true);
    }
    showFrame(end);
    std::vector<int> photos;
    for (const int position : m_grid.touchedBy(start, end))
        if (position >= m_tile_count)
            photos.push_back(gallery.entries()[size_t(position - m_tile_count)]);
    if (end.y < start.y)
        std::ranges::reverse(photos);
    if (!is_new && photos == m_frame->photos)
        return;
    m_frame->photos = std::move(photos);
    gallery.selectSince(*m_frame->before, m_frame->photos, m_frame->keeps_others);
}

void GalleryView::showFrame(model::Point end)
{
    const float width = m_content->GetBox().GetSize().x;
    const float height = std::max(m_grid.height(), m_viewport->GetClientHeight() - 2.0f * topPadding());
    const auto place = [this](Rml::PropertyId start, Rml::PropertyId size, float one, float other, float limit) {
        one = std::clamp(one, 0.0f, limit);
        other = std::clamp(other, 0.0f, limit);
        setPixels(*m_frame->root, start, std::min(one, other));
        setPixels(*m_frame->root, size, std::abs(one - other));
    };
    place(Rml::PropertyId::Left, Rml::PropertyId::Width, m_frame->start.x, end.x, width);
    place(Rml::PropertyId::Top, Rml::PropertyId::Height, m_frame->start.y, end.y, height);
}

void GalleryView::dropFrame()
{
    if (m_frame && m_frame->root)
        m_content->RemoveChild(m_frame->root);
    m_frame.reset();
}

void GalleryView::endFrame(Gallery & gallery)
{
    if (m_list == gallery.listNumber() && m_order_number == gallery.orderNumber() && m_tiles_number == gallery.tilesNumber())
        updateFrame(gallery);
    dropFrame();
}

bool GalleryView::cancelFrame(Gallery & gallery)
{
    const bool is_drawn = m_frame && m_frame->before;
    if (is_drawn && m_list == gallery.listNumber())
        gallery.restore(*m_frame->before);
    dropFrame();
    return is_drawn;
}

float GalleryView::frameSpeed() const
{
    if (!m_frame || !m_frame->before)
        return 0.0f;
    const float dp = Rml::ElementUtilities::GetDensityIndependentPixelRatio(m_viewport), edge = SCROLL_EDGE * dp;
    const float top = m_viewport->GetAbsoluteOffset(Rml::BoxArea::Border).y, page = m_viewport->GetClientHeight();
    const float y = m_frame->pointer.y - top;
    const float depth = y < edge ? y - edge : std::max(0.0f, y - (page - edge));
    const float scrolled = m_viewport->GetScrollTop();
    if (depth < 0.0f ? scrolled <= 0.0f : scrolled >= m_viewport->GetScrollHeight() - page - 0.5f)
        return 0.0f;
    return std::clamp(depth / edge, -FASTEST, FASTEST) * SCROLL_SPEED * dp;
}

bool GalleryView::isFrameScrolling() const
{
    return frameSpeed() != 0.0f;
}

void GalleryView::scrollFrame()
{
    const float speed = frameSpeed();
    if (speed == 0.0f)
        return m_frame->scrolled_at.reset();
    const auto now = std::chrono::steady_clock::now();
    const float time = std::chrono::duration<float, std::milli>(now - m_frame->scrolled_at.value_or(now)).count();
    m_frame->scrolled_at = now;
    const float whole = std::trunc(m_frame->rest += speed * std::min(time, LONGEST_STEP));
    m_frame->rest -= whole;
    if (whole != 0.0f)
        setTop(m_viewport->GetScrollTop() + whole, false);
}

void GalleryView::ProcessEvent(Rml::Event & event)
{
    if (event == Rml::EventId::Mousedown)
        return pressBetween(event);
    const bool with_shift = event.GetParameter("shift_key", 0) != 0;
    bool toggles = event.GetParameter("ctrl_key", 0) != 0;
    bool enlarges = false, is_on_group = false;
    const bool is_second_click = std::exchange(m_is_second_click, event == Rml::EventId::Dblclick);
    if (auto * stars = rmlui_dynamic_cast<StarsElement *>(event.GetTargetElement()))
    {
        if (const int photo = photoAt(stars); photo >= 0 && event == Rml::EventId::Click && !stars->isSecondClick())
            m_callbacks.on_star(photo, stars->starAt(event.GetParameter("mouse_x", 0.0f)));
        return;
    }
    for (const Rml::Element * element = event.GetTargetElement(); element && element != m_viewport;
         element = element->GetParentNode())
    {
        toggles |= element->IsClassSet("tick");
        enlarges |= element->IsClassSet("enlarge");
        is_on_group |= element->IsClassSet("group");
        if (const auto tile = std::ranges::find(m_tiles, element, &Tile::root); tile != m_tiles.end() && tile->position >= 0)
            return m_callbacks.on_tile(tile->position, event == Rml::EventId::Dblclick ? PhotoClick::Open : PhotoClick::Select);
        if (const PhotoDay * day = m_headings.dayOf(element))
        {
            if (event != Rml::EventId::Dblclick)
                m_callbacks.on_day(PhotoDay(*day), toggles);
            return;
        }
        if (const auto frame = std::ranges::find(m_group_frames, element, &GroupFrame::root); frame != m_group_frames.end())
        {
            for (const Rml::Element * clicked = event.GetTargetElement(); clicked != element; clicked = clicked->GetParentNode())
                for (const auto & [name, click] : GROUP_BUTTONS)
                    if (clicked->IsClassSet(name) && event != Rml::EventId::Dblclick && frame->photo >= 0)
                        return m_callbacks.on_group(frame->photo, click);
            return;
        }
        const auto cell = std::ranges::find(m_cells, element, &Cell::root);
        if (cell == m_cells.end() || cell->photo < 0)
            continue;
        if (is_on_group)
        {
            if (event != Rml::EventId::Dblclick && !is_second_click)
                m_callbacks.on_click(cell->photo, PhotoClick::Group);
        }
        else if (enlarges)
        {
            if (event != Rml::EventId::Dblclick)
                m_callbacks.on_click(cell->photo, PhotoClick::Enlarge);
        }
        else if (event != Rml::EventId::Dblclick)
            m_callbacks.on_click(cell->photo, with_shift ? (toggles ? PhotoClick::AddTo : PhotoClick::SelectTo) :
                toggles ? PhotoClick::Toggle : PhotoClick::Select);
        else if (!with_shift && !toggles)
            m_callbacks.on_click(cell->photo, PhotoClick::Open);
        return;
    }
}
}
