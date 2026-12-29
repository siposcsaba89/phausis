#include <app/side_by_side_view.h>

#include <algorithm>
#include <utility>
#include <RmlUi/Core/StringUtilities.h>
#include <app/dialogs.h>
#include <app/explorer.h>
#include <app/stars_element.h>
#include <app/ui.h>
#include <gpu/free_memory.h>
#include <logic/key_texts.h>
#include <logic/messages.h>
#include <system/system.h>

namespace desktop
{
namespace
{
using gpu::PictureSide;

constexpr ShownPhoto::Place LEFT{PictureSide::BesideLeft, PictureSide::BesideLeftDetail, model::ViewId{7}};
constexpr ShownPhoto::Place RIGHT{PictureSide::BesideRight, PictureSide::BesideRightDetail, model::ViewId{8}};

bool isInside(Rml::Element & element, model::Point point)
{
    return element.IsVisible(true) && element.IsPointWithinElement({point.x, point.y});
}
}

SideBySideView::SideBySideView(const Shared & shared, gpu::Graphics & graphics, LargeView & large, MarkTasks & marks,
    OverviewMap & map, std::function<void()> on_ready) :
    m_shared(shared),
    m_gallery(shared.gallery),
    m_graphics(graphics),
    m_large(large),
    m_marks(marks),
    m_map(map),
    m_pictures(graphics.device(), shared.workspace.services().source, on_ready),
    m_kept(shared, graphics.device(), on_ready),
    m_thumbnails(shared.gallery, shared.ui, graphics.thumbnails()),
    m_places{Place{{shared, graphics, m_pictures, m_kept, m_thumbnails, m_photos.views().view(0), LEFT, on_ready}},
        Place{{shared, graphics, m_pictures, m_kept, m_thumbnails, m_photos.views().view(1), RIGHT, on_ready}}}
{
}

void SideBySideView::addActions(Actions & actions)
{
    actions.add("side_by_side", {.run = [this] { isOpen() ? close() : open(); }, .is_on = [this] { return isOpen(); }});
    actions.add("beside_left", {[this] {
        if (m_photos.activePlace() > 0)
            activate(m_photos.activePlace() - 1);
    }});
    actions.add("beside_right", {[this] { activate(m_photos.activePlace() + 1); }});
    const auto other = [this](int direction) {
        return Actions::Behaviour{.run = [this, direction] { exchange(direction); },
            .is_enabled = [this, direction] { return m_photos.other(direction).has_value(); }};
    };
    actions.add("beside_previous", other(-1));
    actions.add("beside_next", other(1));
    actions.add("beside_zoom", {.run = [this] {
            const model::Size canvas = m_photos.views().view(m_photos.activePlace()).canvas();
            toggleZoom(m_photos.activePlace(), {float(canvas.width) * 0.5f, float(canvas.height) * 0.5f});
        },
        .is_on = [this] { return isOpen() && !view().isFit(); }});
    actions.add("take_out", {.run = [this] { takeOut(); }, .is_enabled = [this] { return m_photos.photos().size() > 1; }});
}

std::vector<int> SideBySideView::chosen() const
{
    if (m_gallery.selectedCount() > 1)
        return m_gallery.selection();
    const PhotoGroup * group = m_gallery.groupOf(m_gallery.current());
    return group ? group->photos : std::vector<int>();
}

void SideBySideView::open()
{
    if (isOpen() || !m_shared.is_in_gallery())
        return;
    const int current = m_gallery.current();
    std::vector<int> photos = chosen();
    if (photos.size() < 2 || m_gallery.positionOf(current) < 0)
        return m_shared.tell(simple("beside.choose_photos"));
    m_shared.explorer.leave();
    m_shared.ui.leaveTextField();
    m_shared.ui.document().Focus();
    m_gallery.holdOrder();
    if (const PhotoGroup * group = m_gallery.groupOf(current); group && !group->is_open && m_gallery.selectedCount() == 1)
        m_gallery.toggleGroup(current);
    m_list = m_gallery.listNumber();
    m_was_large = m_large.isOpen();
    m_selected = m_shared.is_for_touch() && m_gallery.selectedCount() > 1 ? photos : std::vector<int>();
    m_direction = 1;
    m_photos.start(std::move(photos), current);
    m_gallery.select(current);
    m_large.close();
    m_shared.redraw();
}

void SideBySideView::close()
{
    if (isOpen())
        end(true);
}

void SideBySideView::leave()
{
    if (isOpen())
        end(false);
}

void SideBySideView::end(bool returns)
{
    m_photos.clear();
    m_pictures.want({});
    m_kept.want({});
    for (Place & place : m_places)
    {
        place.photo.clear();
        place.map.hide();
        place.photo.limit(std::nullopt);
    }
    m_thumbnails.clear();
    if (returns && m_was_large)
        m_large.open();
    m_gallery.releaseOrder();
    if (returns)
        for (const int photo : m_selected)
            if (!m_gallery.isSelected(photo) && m_gallery.positionOf(photo) >= 0)
                m_gallery.toggle(photo);
    m_selected.clear();
    if (returns && !m_was_large)
        m_shared.ui.gallery().showCursor();
    m_shared.redraw();
}

void SideBySideView::activate(size_t place)
{
    m_photos.choose(place);
    m_gallery.select(m_photos.active());
    m_shared.redraw();
}

void SideBySideView::exchange(int direction)
{
    m_direction = direction;
    m_photos.exchange(direction);
    activate(m_photos.activePlace());
}

void SideBySideView::takeOut()
{
    if (!m_photos.takeOut())
        return m_shared.tell(simple("beside.last_photo"));
    activate(m_photos.activePlace());
}

uint64_t SideBySideView::freeMemory() const
{
    return m_assumed_memory.value_or(gpu::memoryOf(m_graphics.device().info()).free);
}

bool SideBySideView::canKeep(const std::vector<KeptPhotos::Wanted> & photos) const
{
    uint64_t free = freeMemory();
    for (const KeptPhotos::Wanted & photo : photos)
        if (const PreviewPictures::Picture kept = m_kept.find(photo))
            free += textureBytes(kept->photo);
    int32_t longest = 0;
    for (size_t i = 0; i < m_photos.shown().size(); ++i)
    {
        const model::Size photo = m_photos.views().view(i).photo();
        longest = std::max({longest, photo.width, photo.height});
    }
    return longestSideFor(free, photos.size()) >= longest;
}

void SideBySideView::keepWhole()
{
    std::vector<KeptPhotos::Wanted> photos;
    std::vector<ShownPhoto *> added;
    for (size_t i = 0; i < m_photos.shown().size(); ++i)
    {
        ShownPhoto & photo = m_places[i].photo;
        if (!photo.shouldBeKept())
            continue;
        photos.push_back(photo.key(photo.photo()));
        if (!m_kept.has(photos.back()))
            added.push_back(&photo);
    }
    if (!added.empty() && !canKeep(photos))
        for (ShownPhoto * photo : added)
        {
            photo->showOnlyParts();
            std::erase(photos, photo->key(photo->photo()));
        }
    if (const std::optional<KeptPhotos::Wanted> next = nextToKeep(photos))
        photos.push_back(*next);
    m_kept.want(photos);
}

std::optional<KeptPhotos::Wanted> SideBySideView::nextToKeep(std::vector<KeptPhotos::Wanted> shown) const
{
    const std::optional<int> next = m_photos.other(m_direction);
    if (!next || m_is_key_held || !m_gallery.photos()[size_t(*next)].is_edited)
        return std::nullopt;
    for (size_t i = 0; i < m_photos.shown().size(); ++i)
        if (const ShownPhoto & photo = m_places[i].photo; !photo.showsKept() && (!photo.showsPreview() || photo.shouldBeKept()))
            return std::nullopt;
    const KeptPhotos::Wanted key = m_places[0].photo.key(*next);
    shown.push_back(key);
    return m_kept.has(key) || (system::hasSpareMemory() && canKeep(shown)) ? std::optional(key) : std::nullopt;
}

std::vector<KeptPhotos::Wanted> SideBySideView::keptAndShown() const
{
    std::vector<KeptPhotos::Wanted> photos;
    for (const int photo : m_photos.shown())
        if (const KeptPhotos::Wanted key = m_places[0].photo.key(photo); m_kept.has(key))
            photos.push_back(key);
    return photos;
}

void SideBySideView::dropNext()
{
    if (isOpen() && m_list == m_gallery.listNumber())
        m_kept.want(keptAndShown());
}

void SideBySideView::dropKept()
{
    const std::vector<KeptPhotos::Wanted> photos = keptAndShown();
    if (photos.empty() || canKeep(photos))
        return;
    for (Place & place : m_places)
        place.photo.showOnlyParts();
    m_kept.want({});
}

void SideBySideView::limitPictures()
{
    if (!view().isFit() || view().isMoving())
        return;
    dropKept();
    const int32_t side = longestSideFor(freeMemory(), m_photos.shown().size());
    for (size_t i = 0; i < m_photos.shown().size(); ++i)
    {
        const model::Size photo = m_photos.views().view(i).photo();
        const bool is_short = side < std::max(photo.width, photo.height);
        m_places[i].photo.limit(is_short ? std::optional(side) : std::nullopt);
    }
}

void SideBySideView::toggleZoom(size_t place, model::Point point)
{
    limitPictures();
    m_photos.views().lead(place);
    view().zoomTo(view().isFit() ? 1.0 : 0.0, point);
    m_shared.redraw();
}

std::optional<size_t> SideBySideView::placeAt(model::Point point) const
{
    for (size_t i = 0; i < m_photos.shown().size(); ++i)
        if (m_places[i].root && isInside(*m_places[i].root, point))
            return i;
    return std::nullopt;
}

model::Point SideBySideView::onCanvas(size_t place, model::Point point) const
{
    const Rml::Vector2f corner = m_places[place].area->GetAbsoluteOffset(Rml::BoxArea::Content);
    return {point.x - corner.x, point.y - corner.y};
}

model::Point SideBySideView::onActive(model::Point point) const
{
    return m_places[m_photos.activePlace()].area ? onCanvas(m_photos.activePlace(), point) : model::Point();
}

bool SideBySideView::press(model::Point point)
{
    const std::optional<size_t> place = placeAt(point);
    if (!place)
        return false;
    m_pressed_place = *place;
    m_pressed = isInside(*m_places[*place].area, point) ? std::optional(onCanvas(*place, point)) : std::nullopt;
    if (m_pressed)
        m_photos.views().lead(*place);
    return true;
}

void SideBySideView::click()
{
    if (m_pressed_place != m_photos.activePlace())
        activate(m_pressed_place);
    else if (m_pressed)
        toggleZoom(m_pressed_place, *m_pressed);
}

void SideBySideView::pressButton(std::string_view name, const Rml::Element & button, float x)
{
    const auto place = std::ranges::find_if(m_places, [&](const Place & other) {
        return other.root && button.Closest(".place") == other.root;
    });
    if (!isOpen() || place == m_places.end())
        return;
    activate(size_t(place - m_places.begin()));
    if (name == "previous" || name == "next")
        exchange(name == "next" ? 1 : -1);
    else if (name == "stars")
        m_marks.clickStar(rmlui_dynamic_cast<StarsElement *>(place->stars)->starAt(x));
    else
        m_shared.actions.run(name == "pick" ? Action("toggle_pick") : Action("toggle_reject"));
}

void SideBySideView::zoomBy(double factor, model::Point point)
{
    const std::optional<size_t> place = placeAt(point);
    if (!place)
        return;
    limitPictures();
    m_photos.views().lead(*place);
    view().zoomBy(factor, onCanvas(*place, point));
}

std::optional<model::Point> SideBySideView::onPressed(model::Point point) const
{
    return m_pressed ? std::optional(onCanvas(m_pressed_place, point)) : std::nullopt;
}

bool SideBySideView::zoomToArea(const PixelRect & area, float smallest_side)
{
    limitPictures();
    m_photos.views().lead(m_pressed_place);
    return view().zoomToArea(area, smallest_side);
}

void SideBySideView::pinch(double factor, model::Point from, model::Point to)
{
    const std::optional<size_t> place = placeAt(from);
    if (!place)
        return;
    limitPictures();
    m_photos.views().lead(*place);
    view().pinch(factor, onCanvas(*place, from), onCanvas(*place, to));
}

void SideBySideView::holdKey(bool is_held)
{
    if (std::exchange(m_is_key_held, is_held) && !is_held && isOpen())
        m_shared.redraw();
}

void SideBySideView::openMenu(model::Point point)
{
    const std::optional<size_t> place = placeAt(point);
    if (!place)
        return;
    activate(*place);
    const int photo = m_photos.active();
    const Texts & texts = m_shared.texts;
    std::vector<MenuItem> items;
    const auto add = [&](std::string_view label, Action action, std::string keys, bool starts_group = false, bool is_enabled = true) {
        items.push_back({.label = texts(label),
            .action = [this, photo, action] {
                if (m_photos.active() == photo)
                    m_shared.actions.run(action);
            },
            .keys = std::move(keys),
            .starts_group = starts_group,
            .is_enabled = is_enabled});
    };
    add("menu.open", "open_selected", "Enter");
    items.push_back({.label = texts("menu.stars"), .action = [this, photo, point] { showStarMenu(photo, point); },
        .keys = textOfStarKeys(m_shared.keys), .starts_group = true});
    add("menu.pick", "pick", m_shared.keyOf("pick"));
    add("menu.reject", "reject", m_shared.keyOf("reject"));
    add("menu.no_flag", "unflag", m_shared.keyOf("unflag"));
    add("menu.take_out", "take_out", m_shared.keyOf("recycle"), true, m_shared.actions.state("take_out").is_enabled);
    add("button.back", "side_by_side", m_shared.keyOf("side_by_side"));
    m_shared.dialogs.showMenu(std::move(items), point);
    m_shared.redraw();
}

void SideBySideView::openMenuByKey()
{
    Rml::Element * area = m_places[m_photos.activePlace()].area;
    if (!area)
        return;
    const Rml::Vector2f middle = area->GetAbsoluteOffset(Rml::BoxArea::Border) + area->GetBox().GetSize(Rml::BoxArea::Border) * 0.5f;
    openMenu({middle.x, middle.y});
}

void SideBySideView::showStarMenu(int photo, model::Point place)
{
    const model::PhotoId id{m_gallery.photos()[size_t(photo)].stamp.path};
    std::vector<MenuItem> items;
    for (int rating = core::Mark::MAX_RATING; rating >= 0; --rating)
        items.push_back({.label = rating > 0 ? m_shared.texts.counted("menu.rate", uint64_t(rating)) : m_shared.texts("menu.no_stars"),
            .action = [this, id, rating] { m_marks.set({id}, {.rating = rating}); },
            .keys = m_shared.keyOf(*Action::find("rate_" + std::to_string(rating)))});
    m_shared.dialogs.showMenu(std::move(items), place);
    m_shared.redraw();
}

void SideBySideView::followGallery()
{
    if (!isOpen())
        return;
    if (!m_shared.is_in_gallery() || m_list != m_gallery.listNumber())
        return leave();
    m_photos.drop([this](int photo) { return m_gallery.photos()[size_t(photo)].is_gone; });
    if (!isOpen())
        end(true);
    else if (m_gallery.current() != m_photos.active())
        m_gallery.select(m_photos.active());
}

void SideBySideView::prepare()
{
    followGallery();
    if (!isOpen())
        return;
    findElements();
    for (size_t i = 0; i < m_places.size(); ++i)
    {
        Place & place = m_places[i];
        const bool is_used = i < m_photos.shown().size();
        place.root->SetClass("used", is_used);
        place.root->SetClass("active", is_used && i == m_photos.activePlace() && m_photos.shown().size() > 1);
        if (is_used)
            place.photo.start(m_photos.shown()[i]);
        else if (place.photo.photo() >= 0)
            place.photo.clear();
    }
    askForPreviews();
    for (size_t i = 0; i < m_photos.shown().size(); ++i)
        m_places[i].photo.take();
}

void SideBySideView::askForPreviews()
{
    std::vector<PreviewPictures::Wanted> pictures;
    for (size_t i = 0; i < m_photos.shown().size(); ++i)
        if (auto wanted = m_places[i].photo.wanted(m_photos.shown()[i]))
            pictures.push_back(std::move(*wanted));
    m_pictures.want(pictures);
}

void SideBySideView::findElements()
{
    Rml::ElementDocument & document = m_shared.ui.document();
    if (std::exchange(m_document, &document) == &document)
        return;
    Rml::Element & all = *document.GetElementById("beside-photos");
    const Rml::ElementPtr pattern = all.RemoveChild(all.GetFirstChild());
    for (Place & place : m_places)
    {
        place.root = all.AppendChild(pattern->Clone());
        place.area = place.root->QuerySelector(".area");
        place.name = place.root->QuerySelector(".name");
        place.stars = place.root->QuerySelector("stars");
        place.sign = place.root->QuerySelector(".badge");
        place.shown_name.clear();
        place.shown_sign.clear();
        place.rating = 0;
        place.photo.attach(*place.area);
        place.map.attach(*place.area->QuerySelector(".overview"));
    }
}

void SideBySideView::forgetElements()
{
    m_document = nullptr;
    for (Place & place : m_places)
    {
        place.root = place.area = place.name = place.stars = place.sign = nullptr;
        place.photo.detach();
        place.map.detach();
    }
}

bool SideBySideView::showCaption(size_t index)
{
    Place & place = m_places[index];
    const GalleryPhoto & photo = m_gallery.photos()[size_t(m_photos.shown()[index])];
    bool is_changed = false;
    const auto set = [&](const char * name, bool is_set) {
        is_changed |= place.root->IsClassSet(name) != is_set;
        place.root->SetClass(name, is_set);
    };
    set("rated", photo.mark.rating > 0);
    set("picked", photo.mark.flag == core::Flag::Picked);
    set("rejected", photo.mark.flag == core::Flag::Rejected);
    set("edited", photo.is_edited);
    set("first", !m_photos.otherOf(index, -1));
    set("last", !m_photos.otherOf(index, 1));
    std::string sign = place.photo.sign();
    set("unfinished", !sign.empty());
    if (std::exchange(place.rating, photo.mark.rating) != photo.mark.rating)
        place.stars->SetAttribute("rating", photo.mark.rating);
    const auto write = [&](Rml::Element & element, std::string & shown, std::string text) {
        if (shown == text)
            return;
        element.SetInnerRML(Rml::StringUtilities::EncodeRml(text));
        shown = std::move(text);
        is_changed = true;
    };
    write(*place.name, place.shown_name, photo.name);
    write(*place.sign, place.shown_sign, std::move(sign));
    return is_changed;
}

bool SideBySideView::sync()
{
    if (!isOpen())
        return false;
    std::vector<int> near_photos(m_photos.shown().begin(), m_photos.shown().end());
    for (const int direction : {1, -1})
        if (const std::optional<int> other = m_photos.other(direction))
            near_photos.push_back(*other);
    m_thumbnails.want(std::move(near_photos));
    LinkedViews & views = m_photos.views();
    const bool may_render = !m_is_key_held && !view().isMoving();
    const size_t count = m_photos.shown().size();
    for (size_t i = 0; i < count; ++i)
    {
        const Rml::Vector2f canvas = m_places[i].area->GetBox().GetSize().Round();
        views.view(i).setCanvas({int32_t(canvas.x), int32_t(canvas.y)});
        views.setPhotoSize(i, m_places[i].photo.measure(may_render));
    }
    views.follow();
    m_map.follow(views.view(m_photos.activePlace()), PhotoMap::BOTTOM);
    bool is_changed = false;
    for (size_t i = 0; i < count; ++i)
    {
        is_changed |= m_places[i].photo.place();
        if (i == m_photos.activePlace())
            m_places[i].map.show(m_map, m_places[i].photo);
        else
            m_places[i].map.hide();
        is_changed |= showCaption(i);
    }
    keepWhole();
    return is_changed;
}

void SideBySideView::update()
{
    followGallery();
    if (!isOpen())
    {
        for (Place & place : m_places)
            place.photo.dropRendered();
        return;
    }
    for (const int photo : m_thumbnails.take())
        if (std::ranges::contains(m_photos.shown(), photo))
            m_shared.redraw();
    if (std::ranges::any_of(m_places, [](const Place & place) { return place.photo.hasNews(); }))
        m_shared.redraw();
}

bool SideBySideView::isIdle() const
{
    if (!m_pictures.isIdle() || view().isMoving())
        return false;
    for (size_t i = 0; i < m_photos.shown().size(); ++i)
        if (m_places[i].photo.photo() != m_photos.shown()[i] || !m_places[i].photo.isIdle())
            return false;
    return true;
}

bool SideBySideView::hasRendered() const
{
    return std::ranges::any_of(m_places, [](const Place & place) { return place.photo.hasRendered(); });
}

void SideBySideView::forgetRendered()
{
    for (Place & place : m_places)
        place.photo.forgetRendered();
}

void SideBySideView::describe(WindowContent & content) const
{
    content.is_side_by_side = isOpen();
    if (!isOpen())
        return;
    const std::vector<int> & photos = m_photos.photos();
    const auto position = std::ranges::find(photos, m_photos.active()) - photos.begin();
    content.rating = m_gallery.photos()[size_t(m_photos.active())].mark.rating;
    if (m_photos.hasMore())
        content.beside_position = m_shared.texts("large.position", {{"number", m_shared.texts.count(uint64_t(position) + 1)},
            {"count", m_shared.texts.count(photos.size())}});
}
}
