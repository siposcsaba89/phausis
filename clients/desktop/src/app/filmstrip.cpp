#include "app/filmstrip.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <RmlUi/Core/ElementDocument.h>

namespace desktop
{
namespace
{
constexpr float CELL_WIDTH = 1.41f; /// for each pixel of the height
constexpr float DRAG_START = 0.1f; /// of a cell
constexpr double BESIDE_CURRENT = 1.5; /// half of it and its neighbour stay in sight
}

void Filmstrip::attach(Rml::Element & strip)
{
    m_strip = &strip;
    m_pattern = strip.RemoveChild(strip.GetFirstChild());
    m_cells.clear();
    m_cells.push_back(createCell());
    m_strip->SetProperty(Rml::PropertyId::Height, Rml::Property(m_height, Rml::Unit::PX));
    m_strip->GetOwnerDocument()->UpdateDocument();
}

void Filmstrip::setHeight(float height)
{
    if (std::exchange(m_height, height) == height || !m_strip)
        return;
    m_strip->SetProperty(Rml::PropertyId::Height, Rml::Property(height, Rml::Unit::PX));
    for (Cell & cell : m_cells)
        setWidth(cell);
}

void Filmstrip::setWidth(Cell & cell)
{
    cell.root->SetProperty(Rml::PropertyId::Width, Rml::Property(std::round(m_height * CELL_WIDTH), Rml::Unit::PX));
}

void Filmstrip::fit(const Gallery & gallery)
{
    m_photos.clear();
    m_width = m_strip->IsVisible(true) ? m_strip->GetClientWidth() : 0.0f;
    m_cell_width = m_cells.front().root->GetOffsetWidth();
    ThumbnailElement & picture = *m_cells.front().picture;
    m_picture_place = {picture.GetOffsetLeft(), picture.GetOffsetTop()};
    m_picture_size = picture.GetBox().GetSize();
    const int current = gallery.positionOf(gallery.current());
    if (m_width <= 0.0f || m_cell_width <= 0.0f || current < 0)
        return;
    followCurrent(gallery);
    keepInside(gallery);
    const float beside_middle = m_ahead != 0.0 ? 0.5f : 0.0f;
    m_around = std::max(0, int(std::ceil((m_width / m_cell_width - 1.0f) * 0.5f + beside_middle)));
    const int middle = middlePosition(gallery);
    m_photos.push_back(gallery.entries()[size_t(middle)]);
    for (int step = 1; step <= m_around; ++step)
        for (const int position : {middle + step, middle - step})
            if (position >= 0 && position < int(gallery.entries().size()))
                m_photos.push_back(gallery.entries()[size_t(position)]);
}

bool Filmstrip::show(const Gallery & gallery, const std::function<ThumbnailStore *(int photo)> & store_of)
{
    if (m_photos.empty())
        return false;
    bool is_changed = false;
    const size_t count = size_t(2 * m_around + 1);
    if (m_cells.size() != count)
    {
        for (; m_cells.size() > count; m_cells.pop_back())
            m_strip->RemoveChild(m_cells.back().root);
        for (Cell & cell : m_cells)
            hide(cell);
        while (m_cells.size() < count)
            m_cells.push_back(createCell());
        is_changed = true;
    }
    const int current = gallery.positionOf(gallery.current());
    const int middle = middlePosition(gallery);
    for (int position = middle - m_around; position <= middle + m_around; ++position)
    {
        Cell & cell = m_cells[size_t(position + int(count)) % count];
        if (position < 0 || position >= int(gallery.entries().size()))
        {
            if (cell.photo >= 0)
            {
                hide(cell);
                is_changed = true;
            }
            continue;
        }
        const int index = gallery.entries()[size_t(position)];
        const GalleryPhoto & photo = gallery.photos()[size_t(index)];
        const float left = std::round(m_width * 0.5f + (float(position - current - m_ahead) - 0.5f) * m_cell_width);
        const bool other_photo = std::exchange(cell.photo, index) != index;
        if (other_photo)
            cell.root->SetProperty(Rml::PropertyId::Visibility, Rml::Property(Rml::Style::Visibility::Visible));
        if (other_photo || cell.left != left)
        {
            cell.left = left;
            cell.root->SetProperty(Rml::PropertyId::Left, Rml::Property(left, Rml::Unit::PX));
            is_changed = true;
        }
        const auto set = [&](const char * name, bool is_set) {
            is_changed |= cell.root->IsClassSet(name) != is_set;
            cell.root->SetClass(name, is_set);
        };
        set("current", position == current);
        set("rated", photo.mark.rating > 0);
        set("picked", photo.mark.flag == core::Flag::Picked);
        set("edited", photo.is_edited);
        const PhotoGroup * group = gallery.groupOf(index);
        set("closed-group", group && !group->is_open);
        set("open-group", group && group->is_open);
        if (const int count = group ? int(group->photos.size()) : 0; std::exchange(cell.group_count, count) != count)
        {
            cell.number->SetInnerRML(std::to_string(count));
            is_changed = true;
        }
        set("rejected", photo.mark.flag == core::Flag::Rejected);
        if (std::exchange(cell.rating, photo.mark.rating) != photo.mark.rating)
            cell.stars->SetAttribute("rating", photo.mark.rating);

        ThumbnailStore * store = store_of(index);
        const ThumbnailStore::Slot * slot = store ? store->find(index) : nullptr;
        const std::optional<gpu::ThumbnailAtlas::Place> place = slot ? slot->place : std::nullopt;
        if (!place)
            cell.picture->clear();
        else if (other_photo || cell.shown != place || cell.shown_version != slot->version)
            store->show(*cell.picture, *slot);
        if (place)
            is_changed |= placeMarks(cell, slot->size);
        cell.shown = place;
        cell.shown_version = slot ? slot->version : 0;
    }
    return is_changed;
}

std::optional<int> Filmstrip::photoAt(const Gallery & gallery, float x) const
{
    if (m_photos.empty())
        return std::nullopt;
    const float from_middle = x - m_strip->GetAbsoluteOffset(Rml::BoxArea::Padding).x - m_width * 0.5f;
    return gallery.neighbour(int(std::round(from_middle / m_cell_width + m_ahead)));
}

void Filmstrip::press(float x)
{
    m_pressed = x;
    m_was_dragged = false;
}

bool Filmstrip::drag(const Gallery & gallery, float x)
{
    if (!m_pressed || (!m_was_dragged && std::abs(x - *m_pressed) < m_cell_width * DRAG_START))
        return false;
    m_was_dragged = true;
    return scroll(gallery, std::exchange(*m_pressed, x) - x);
}

bool Filmstrip::scroll(const Gallery & gallery, float distance)
{
    if (m_photos.empty() || m_current != gallery.current())
        return false;
    const double before = m_ahead;
    m_ahead += distance / m_cell_width;
    keepInside(gallery);
    return m_ahead != before;
}

int Filmstrip::middlePosition(const Gallery & gallery) const
{
    return gallery.positionOf(m_current) + int(std::round(m_ahead));
}

void Filmstrip::followCurrent(const Gallery & gallery)
{
    const int before = std::exchange(m_current, gallery.current());
    if (before == m_current)
        return;
    const double farthest = std::max(0.0, m_width / m_cell_width * 0.5 - BESIDE_CURRENT);
    const int position = gallery.positionOf(before);
    m_ahead = position < 0 ? 0.0 : std::clamp(position + m_ahead - gallery.positionOf(m_current), -farthest, farthest);
}

void Filmstrip::keepInside(const Gallery & gallery)
{
    const int current = gallery.positionOf(m_current);
    m_ahead = std::clamp(m_ahead, double(-current), double(int(gallery.entries().size()) - 1 - current));
}

Rml::Element * Filmstrip::elementOf(int photo) const
{
    const auto cell = std::ranges::find(m_cells, photo, &Cell::photo);
    return photo >= 0 && cell != m_cells.end() ? cell->root : nullptr;
}

bool Filmstrip::placeMarks(Cell & cell, model::Size picture)
{
    const Rml::Vector2f size(float(picture.width), float(picture.height));
    const Rml::Vector2f shown = (size * std::min(m_picture_size.x / size.x, m_picture_size.y / size.y)).Round();
    const Rml::Vector2f place = (m_picture_place + (m_picture_size - shown) * 0.5f).Round();
    if (cell.marks_place == place && cell.marks_size == shown)
        return false;
    cell.marks_place = place;
    cell.marks_size = shown;
    for (const auto & [property, value] : {std::pair(Rml::PropertyId::Left, place.x), {Rml::PropertyId::Top, place.y},
             {Rml::PropertyId::Width, shown.x}, {Rml::PropertyId::Height, shown.y}})
        cell.marks->SetProperty(property, Rml::Property(value, Rml::Unit::PX));
    return true;
}

Filmstrip::Cell Filmstrip::createCell()
{
    Cell cell;
    cell.root = m_strip->AppendChild(m_pattern->Clone());
    cell.picture = rmlui_dynamic_cast<ThumbnailElement *>(cell.root->QuerySelector("thumbnail"));
    cell.marks = cell.root->QuerySelector(".over");
    cell.number = cell.root->QuerySelector(".number");
    cell.stars = rmlui_dynamic_cast<StarsElement *>(cell.root->QuerySelector("stars"));
    setWidth(cell);
    return cell;
}

void Filmstrip::hide(Cell & cell)
{
    cell.photo = -1;
    cell.root->SetProperty(Rml::PropertyId::Visibility, Rml::Property(Rml::Style::Visibility::Hidden));
}
}
