#include "app/gallery_view.h"

#include <algorithm>
#include <cmath>
#include <RmlUi/Core/ElementDocument.h>
#include <RmlUi/Core/ElementUtilities.h>
#include <RmlUi/Core/Factory.h>
#include <RmlUi/Core/RenderManager.h>
#include <RmlUi/Core/Event.h>
#include <RmlUi/Core/StringUtilities.h>

namespace desktop
{
namespace
{
constexpr float GAP = 12.0f;
constexpr float TEXT_HEIGHT = 58.0f;
/// The bar for the selected photos gives up these parts of the footer when the gallery is narrower, in dp.
constexpr float WITH_SORTING = 1040.0f;
constexpr float WITH_LABELS = 840.0f;
constexpr float WITH_SIZE = 560.0f;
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
}

GalleryView::GalleryView(Rml::Element & viewport, gpu::ThumbnailAtlas & atlas, const Texts & texts,
    Callbacks callbacks) :
    m_atlas(atlas),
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
    for (const Rml::EventId event : {Rml::EventId::Click, Rml::EventId::Dblclick})
        m_viewport->AddEventListener(event, this);
}

void GalleryView::detach()
{
    for (const Rml::EventId event : {Rml::EventId::Click, Rml::EventId::Dblclick})
        m_viewport->RemoveEventListener(event, this);
    for (const Cell & cell : m_cells)
        m_content->RemoveChild(cell.root);
    m_cells.clear();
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

Grid GalleryView::fit(int count) const
{
    const float dp = Rml::ElementUtilities::GetDensityIndependentPixelRatio(m_viewport);
    return Grid::fit(count, m_content->GetBox().GetSize().x, {.cell_width = std::round(m_cell_width * dp),
        .gap = std::round(GAP * dp),
        .text_height = std::round(TEXT_HEIGHT * dp)});
}

float GalleryView::topPadding() const
{
    return m_viewport->GetBox().GetEdge(Rml::BoxArea::Padding, Rml::BoxEdge::Top);
}

void GalleryView::setTop(float top, bool smooth)
{
    m_viewport->ScrollTo({0.0f, std::max(0.0f, top)}, smooth ? Rml::ScrollBehavior::Smooth : Rml::ScrollBehavior::Instant);
}

float GalleryView::topAfterChange(const Gallery & gallery, const Grid & old_grid, float top) const
{
    const float page = m_viewport->GetClientHeight();
    const int selected = gallery.positionOf(gallery.current());
    const auto centred = [&](int position) {
        return m_grid.origin(position).y + topPadding() - (page - m_grid.cell_height) * 0.5f;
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
    const int old = int(anchor - m_visible_photos.begin()) + m_visible.first;
    return top + m_grid.origin(gallery.positionOf(*anchor)).y - old_grid.origin(old).y;
}

bool GalleryView::sync(Gallery & gallery)
{
    const float page = m_viewport->GetClientHeight();
    if (page <= 0.0f)
        return false;
    if (std::exchange(m_list, gallery.listNumber()) != gallery.listNumber())
        dropSlots();

    const Grid grid = fit(int(gallery.shown().size()));
    const bool new_grid = !(grid == m_grid);
    const bool new_order = m_order_number != gallery.orderNumber();
    bool new_size = false;
    float top = m_was_hidden ? m_top : m_viewport->GetScrollTop();
    if (new_grid || new_order || m_was_hidden)
    {
        const Grid old_grid = std::exchange(m_grid, grid);
        setPixels(*m_content, Rml::PropertyId::Height, m_grid.height());
        m_viewport->GetOwnerDocument()->UpdateDocument();
        top = topAfterChange(gallery, old_grid, top);
        setTop(top, false);
        top = m_viewport->GetScrollTop();
        new_size = m_grid.columns != old_grid.columns || m_grid.cell_width != old_grid.cell_width;
        if (gallery.current() >= 0 && ((m_was_hidden && !m_was_moved) ||
            (new_size && std::ranges::contains(m_visible_photos, gallery.current()))))
            m_scroll_to = gallery.current();
    }
    if (const int position = m_scroll_to ? gallery.positionOf(*m_scroll_to) : -1; position >= 0)
    {
        const float wanted = m_grid.topToShow(position, top, page - 2.0f * topPadding());
        if (std::abs(wanted - top) >= 1.0f)
        {
            const bool near_by = !m_was_hidden && !new_size && std::abs(wanted - top) < page * 1.5f;
            setTop(wanted, near_by);
            top = m_viewport->GetScrollTop();
        }
    }
    m_scroll_to.reset();
    if (top != m_top)
        m_downwards = top > m_top;
    m_top = top;
    m_order_number = gallery.orderNumber();
    if (!gallery.photos().empty() || !gallery.isListing())
        m_view_number = gallery.viewNumber();

    m_viewport->SetClass("several", gallery.selectedCount() > 1);
    const float width = m_viewport->GetOffsetWidth() / Rml::ElementUtilities::GetDensityIndependentPixelRatio(m_viewport);
    Rml::Element & photos = *m_viewport->GetParentNode();
    photos.SetClass("narrow", width < WITH_SORTING);
    photos.SetClass("narrower", width < WITH_LABELS);
    photos.SetClass("narrowest", width < WITH_SIZE);
    m_viewport->SetClass("fits", m_viewport->GetScrollHeight() <= page + 0.5f);

    const float start = m_top - topPadding();
    m_visible = m_grid.between(start, start + page);
    const auto shown = gallery.shown().begin();
    m_visible_photos.assign(shown + m_visible.first, shown + m_visible.last);
    m_near = m_grid.toLoad(start, page, m_downwards, ROWS_AHEAD, ROWS_BEHIND);
    for (int & near_by : m_near)
        near_by = gallery.shown()[size_t(near_by)];

    takeThumbnails(gallery);
    askForThumbnails(gallery);
    const float around = ROWS_AROUND * (m_grid.cell_height + m_grid.gap);
    assignCells(gallery, m_grid.between(start - around, start + page + around), new_grid || new_order || m_was_hidden);
    m_was_hidden = false;
    m_was_moved = false;
    return true;
}

void GalleryView::hide(Gallery & gallery)
{
    if (m_was_hidden)
        return;
    m_was_hidden = true;
    gallery.want({});
}

void GalleryView::scrollTo(int photo)
{
    m_scroll_to = photo;
}

void GalleryView::move(Gallery & gallery, GridMove direction, bool extends)
{
    int position = gallery.positionOf(gallery.current());
    extends &= position >= 0;
    if (position < 0 && direction != GridMove::Last)
        position = m_visible.first < m_visible.last ? m_visible.first : -1;
    else
        position = m_grid.move(position, direction, m_viewport->GetClientHeight());
    if (position < 0 || position >= int(gallery.shown().size()))
        return;
    const int photo = gallery.shown()[size_t(position)];
    if (extends)
        gallery.selectTo(photo, false);
    else
        gallery.select(photo);
    scrollTo(photo);
}

void GalleryView::dropSlots()
{
    for (const auto & [photo, slot] : m_slots)
        if (slot.place)
            m_atlas.remove(*slot.place);
    m_slots.clear();
    for (Cell & cell : m_cells)
        cell.photo = -1;
}

void GalleryView::takeThumbnails(Gallery & gallery)
{
    for (ThumbnailResult & result : gallery.takeThumbnails(MOST_IN_FRAME))
    {
        if (!std::ranges::contains(m_near, result.id.photo))
            continue;
        Slot & slot = m_slots[result.id.photo];
        if (slot.place)
            m_atlas.remove(*slot.place);
        slot = {.version = result.id.version};
        if (!result.thumbnail)
            continue;
        slot.size = result.thumbnail->full.size;
        slot.place = m_atlas.add(std::move(result.thumbnail->full), std::move(result.thumbnail->half));
    }
}

void GalleryView::askForThumbnails(Gallery & gallery)
{
    std::erase_if(m_slots, [&](const auto & entry) {
        if (std::ranges::contains(m_near, entry.first))
            return false;
        if (entry.second.place)
            m_atlas.remove(*entry.second.place);
        return true;
    });
    std::vector<int> wanted;
    for (const int photo : m_near)
    {
        const auto slot = m_slots.find(photo);
        if (slot == m_slots.end() || slot->second.version != gallery.photos()[size_t(photo)].version)
            wanted.push_back(photo);
    }
    gallery.want(std::move(wanted));
}

void GalleryView::assignCells(const Gallery & gallery, CellRange range, bool replace_all)
{
    std::vector<bool> covered(size_t(range.last - range.first));
    std::vector<size_t> free;
    for (size_t i = 0; i < m_cells.size(); ++i)
    {
        Cell & cell = m_cells[i];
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
            m_cells.push_back(createCell());
            free.push_back(m_cells.size() - 1);
        }
        Cell & cell = m_cells[free.back()];
        free.pop_back();
        cell.position = position;
        cell.root->SetProperty(Rml::PropertyId::Visibility, Rml::Property(Rml::Style::Visibility::Visible));
        place(cell);
    }
    for (const size_t i : free)
        if (std::exchange(m_cells[i].position, -1) >= 0)
            m_cells[i].root->SetProperty(Rml::PropertyId::Visibility, Rml::Property(Rml::Style::Visibility::Hidden));
    for (Cell & cell : m_cells)
        if (cell.position >= 0)
            refreshCell(cell, gallery);

    const size_t most = size_t(range.last - range.first) + size_t(2 * m_grid.columns);
    while (m_cells.size() > most)
    {
        const auto spare = std::ranges::find(m_cells, -1, &Cell::position);
        m_content->RemoveChild(spare->root);
        m_cells.erase(spare);
    }
}

void GalleryView::refreshCell(Cell & cell, const Gallery & gallery)
{
    const int index = gallery.shown()[size_t(cell.position)];
    const GalleryPhoto & photo = gallery.photos()[size_t(index)];
    const bool other_photo = std::exchange(cell.photo, index) != index;
    if (const std::string name = Rml::StringUtilities::EncodeRml(photo.name); cell.name->GetText() != name)
        cell.name->SetText(name);
    if (const std::string time = photo.capture_time ? m_texts.date(*photo.capture_time) : std::string();
        cell.time->GetText() != time)
        cell.time->SetText(time);
    cell.root->SetClass("current", index == gallery.current());
    cell.root->SetClass("selected", gallery.isSelected(index));
    cell.root->SetClass("edited", photo.is_edited);
    cell.root->SetClass("with-jpeg", photo.has_jpeg);
    cell.root->SetClass("rated", photo.mark.rating > 0);
    cell.root->SetClass("picked", photo.mark.flag == core::Flag::Picked);
    cell.root->SetClass("rejected", photo.mark.flag == core::Flag::Rejected);
    if (std::exchange(cell.rating, photo.mark.rating) != photo.mark.rating)
        cell.stars->SetAttribute("rating", photo.mark.rating);

    const auto slot = m_slots.find(index);
    const bool is_known = slot != m_slots.end();
    const std::optional<gpu::ThumbnailAtlas::Place> place = is_known ? slot->second.place : std::nullopt;
    cell.root->SetClass("loaded", place.has_value());
    cell.root->SetClass("unreadable", is_known && !place && !photo.is_arriving);
    if (!place)
        cell.picture->clear();
    else if (other_photo || cell.shown != place || cell.shown_version != slot->second.version)
        cell.picture->show(texture(place->page), m_atlas.area(*place, slot->second.size), slot->second.size);
    cell.shown = place;
    cell.shown_version = is_known ? slot->second.version : 0;
}

void GalleryView::place(const Cell & cell)
{
    const model::Point origin = m_grid.origin(cell.position);
    setPixels(*cell.root, Rml::PropertyId::Left, origin.x);
    setPixels(*cell.root, Rml::PropertyId::Top, origin.y);
    setPixels(*cell.root, Rml::PropertyId::Width, m_grid.cell_width);
    setPixels(*cell.root, Rml::PropertyId::Height, m_grid.cell_height);
}

GalleryView::Cell GalleryView::createCell()
{
    Cell cell;
    cell.root = m_content->AppendChild(m_pattern->Clone());
    cell.picture = rmlui_dynamic_cast<ThumbnailElement *>(cell.root->QuerySelector("thumbnail"));
    cell.name = textIn(cell.root->QuerySelector(".name"));
    cell.time = textIn(cell.root->QuerySelector(".time"));
    cell.stars = rmlui_dynamic_cast<StarsElement *>(cell.root->QuerySelector("stars"));
    return cell;
}

Rml::Texture GalleryView::texture(int page)
{
    const auto known = m_textures.find(page);
    if (known != m_textures.end())
        return known->second;
    return m_textures[page] = m_viewport->GetRenderManager()->MakeCallbackTexture(
        [&atlas = m_atlas, page](const Rml::CallbackTextureInterface & target) {
            target.SetTextureHandle(Rml::TextureHandle(&atlas.texture(page)), {1, 1});
            return true;
        });
}

int GalleryView::missing(const Gallery & gallery) const
{
    return int(std::ranges::count_if(m_visible_photos, [&](int photo) {
        const auto slot = m_slots.find(photo);
        return slot == m_slots.end() || slot->second.version != gallery.photos()[size_t(photo)].version;
    }));
}

int GalleryView::visible() const
{
    return m_visible.last - m_visible.first;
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

size_t GalleryView::cells() const
{
    return m_cells.size();
}

void GalleryView::ProcessEvent(Rml::Event & event)
{
    const bool with_shift = event.GetParameter("shift_key", 0) != 0;
    bool toggles = event.GetParameter("ctrl_key", 0) != 0;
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
        const auto cell = std::ranges::find(m_cells, element, &Cell::root);
        if (cell == m_cells.end() || cell->photo < 0)
            continue;
        if (event != Rml::EventId::Dblclick)
            m_callbacks.on_click(cell->photo, with_shift ? (toggles ? PhotoClick::AddTo : PhotoClick::SelectTo) :
                toggles ? PhotoClick::Toggle : PhotoClick::Select);
        else if (!with_shift && !toggles)
            m_callbacks.on_click(cell->photo, PhotoClick::Open);
        return;
    }
}
}
