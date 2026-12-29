#include "app/large_view.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>
#include <SDL3/SDL_timer.h>
#include <core/file_system.h>
#include "app/explorer.h"
#include "app/ui.h"
#include <gpu/free_memory.h>
#include "logic/folder_tree.h"
#include <logic/side_by_side.h>
#include <logic/touch_gesture.h>
#include "system/system.h"

namespace desktop
{
namespace
{
constexpr std::chrono::milliseconds MARKED_STAYS(3500);
constexpr float HIGHEST_STRIP = 0.4f; /// of the window
constexpr float SMALLEST_TABLET = 600.0f, MOST_ROOM_BELOW = 120.0f; /// dp
constexpr float USUAL_SHAPE = 1.5f; /// of a photo
constexpr float FILM_STEP = 5.0f; /// of the slider
constexpr ShownPhoto::Place PLACE{gpu::PictureSide::Large, gpu::PictureSide::LargeDetail, model::ViewId{6}};
}

LargeView::LargeView(const Shared & shared, gpu::Graphics & graphics, OverviewMap & map, std::function<void()> on_ready) :
    m_shared(shared),
    m_gallery(shared.gallery),
    m_graphics(graphics),
    m_pictures(graphics.device(), shared.workspace.services().source, on_ready),
    m_kept(shared, graphics.device(), on_ready),
    m_thumbnails(shared.gallery, shared.ui, graphics.thumbnails()),
    m_shown(shared, graphics, m_pictures, m_kept, m_thumbnails, m_view, PLACE, std::move(on_ready)),
    m_map(map)
{
}

void LargeView::addActions(Actions & actions)
{
    actions.add("large_view", {.run = [this] { m_is_open ? close() : open(); }, .is_on = [this] { return m_is_open; }});
    const auto step = [this](int direction) {
        return Actions::Behaviour{.run = [this, direction] { goTo(m_gallery.neighbour(direction), direction); },
            .is_enabled = [this, direction] { return m_gallery.neighbour(direction).has_value(); }};
    };
    actions.add("large_previous", step(-1));
    actions.add("large_next", step(1));
    actions.add("large_first", {[this] { goTo(m_gallery.entries().front(), 1); }});
    actions.add("large_zoom", {.run = [this] { toggleZoom({float(m_view.canvas().width) * 0.5f, float(m_view.canvas().height) * 0.5f}); },
        .is_on = [this] { return !m_view.isFit(); }});
    actions.add("large_last", {[this] { goTo(m_gallery.entries().back(), -1); }});
}

void LargeView::open()
{
    if (m_is_open || !m_shared.is_in_gallery() || m_gallery.positionOf(m_gallery.current()) < 0)
        return;
    m_shared.explorer.leave();
    m_shared.ui.leaveTextField();
    m_shared.ui.document().Focus();
    m_is_open = true;
    m_list = m_gallery.listNumber();
    m_direction = 1;
    m_view = {};
    m_filmstrip.centre();
    m_gallery.holdOrder();
    m_shared.redraw();
}

void LargeView::close()
{
    if (!std::exchange(m_is_open, false))
        return;
    m_reads_ahead = false;
    m_marked.reset();
    m_pictures.want({});
    m_kept.want({});
    m_shown.clear();
    m_photo_map.hide();
    m_thumbnails.clear();
    m_gallery.releaseOrder();
    m_shared.redraw();
}

void LargeView::goTo(std::optional<int> photo, int direction)
{
    if (!photo)
        return;
    m_direction = direction;
    m_gallery.select(*photo);
}

void LargeView::showChanged(const core::Job & job)
{
    if (!m_is_open)
        return;
    m_marked.reset();
    const auto is_changed = [&](int photo) {
        const std::filesystem::path & path = m_gallery.photos()[size_t(photo)].stamp.path;
        return std::ranges::any_of(job.items, [&](const core::JobItem & item) {
            return item.photo.path == path || (item.result && *item.result && (*item.result)->moved.photo == path);
        });
    };
    if (is_changed(m_gallery.current()))
        return;
    for (const std::vector<int> & photos : {m_gallery.entries(), m_gallery.shown()})
        if (const auto changed = std::ranges::find_if(photos, is_changed); changed != photos.end())
            return m_gallery.select(*changed);
}

void LargeView::press(model::Point point)
{
    m_pressed = onCanvas(point);
}

void LargeView::click()
{
    toggleZoom(m_pressed);
}

void LargeView::toggleZoom(model::Point point)
{
    m_view.zoomTo(m_view.isFit() ? 1.0 : 0.0, point);
}

void LargeView::zoomBy(double factor, model::Point point)
{
    m_view.zoomBy(factor, onCanvas(point));
}

void LargeView::pinch(double factor, model::Point from, model::Point to)
{
    m_view.pinch(factor, onCanvas(from), onCanvas(to));
}

model::Point LargeView::onCanvas(model::Point point) const
{
    if (!m_canvas)
        return {};
    const Rml::Vector2f corner = m_canvas->GetAbsoluteOffset(Rml::BoxArea::Content);
    return {point.x - corner.x, point.y - corner.y};
}

void LargeView::holdKey(bool is_held)
{
    if (std::exchange(m_is_key_held, is_held) && !is_held && m_is_open)
        m_shared.redraw();
}

void LargeView::marked(const core::MarkPatch & patch)
{
    const bool is_set = patch.rating.value_or(0) > 0 || patch.flag.value_or(core::Flag::None) != core::Flag::None;
    if (m_is_open && is_set && m_shared.is_for_touch())
        m_marked = {.photo = m_gallery.current(),
            .text = patch.rating ? m_shared.texts.counted("menu.rate", uint64_t(*patch.rating)) :
                m_shared.texts(patch.flag == core::Flag::Picked ? "menu.pick" : "menu.reject"),
            .sign = patch.rating ? "full_star" : patch.flag == core::Flag::Picked ? "flag" : "reject",
            .until = std::chrono::steady_clock::now() + MARKED_STAYS};
    if (m_is_open && is_set && m_shared.explorer.goesOnAfterMark())
        if (const std::optional<int> next = m_gallery.neighbour(1))
        {
            m_came_at = double(SDL_GetTicksNS()) / 1e6;
            goTo(next, 1);
        }
}

bool LargeView::takesTap(double pressed_at) const
{
    return !m_came_at || isForNewPhoto(pressed_at, *m_came_at);
}

void LargeView::prepare()
{
    if (!m_is_open)
        return;
    const int current = m_gallery.current();
    if (!m_shared.is_in_gallery() || m_list != m_gallery.listNumber() || m_gallery.positionOf(current) < 0)
        return close();
    if (m_shown.start(current))
        m_reads_ahead = false;
    askForPreviews();
    m_shown.take();
    keepWhole();
    const float highest = float(m_shared.ui.context().GetDimensions().y) * HIGHEST_STRIP;
    m_filmstrip.setHeight(std::round(std::min(filmHeight() * m_shared.ui.context().GetDensityIndependentPixelRatio(), highest)));
}

void LargeView::keepWhole()
{
    const KeptPhotos::Wanted photo = m_shown.key(m_shown.photo());
    if (m_kept.has(photo))
        return;
    m_kept.want({});
    if (m_is_key_held || m_view.isFit() || !m_shown.showsRendered() || !m_shown.shouldBeKept())
        return;
    const model::Size size = m_view.photo();
    if (longestSideFor(gpu::memoryOf(m_graphics.device().info()).free, 1) < std::max(size.width, size.height))
        m_shown.showOnlyParts();
    else
        m_kept.want({photo});
}

void LargeView::askForPreviews()
{
    std::vector<PreviewPictures::Wanted> pictures;
    const auto add = [&](int photo) {
        if (auto wanted = m_shown.wanted(photo))
            pictures.push_back(std::move(*wanted));
    };
    add(m_shown.photo());
    if (const std::optional<int> next = m_gallery.neighbour(m_direction); next && m_reads_ahead)
        add(*next);
    m_pictures.want(pictures);
}

void LargeView::dropPrepared()
{
    if (m_is_open && std::exchange(m_reads_ahead, false) && m_shown.photo() >= 0)
        askForPreviews();
}

void LargeView::painted()
{
    if (!m_is_open || m_reads_ahead || !isShown() || !system::hasSpareMemory())
        return;
    m_reads_ahead = true;
    askForPreviews();
}

std::optional<core::Time> LargeView::nextDeadline() const
{
    return m_marked ? std::optional(m_marked->until) : std::nullopt;
}

void LargeView::update()
{
    if (m_marked && std::chrono::steady_clock::now() >= m_marked->until)
    {
        m_marked.reset();
        m_shared.redraw();
    }
    if (!m_is_open)
        m_shown.dropRendered();
    if (!m_is_open || m_list != m_gallery.listNumber() || m_shown.photo() < 0)
        return;
    for (const int photo : m_thumbnails.take())
        if ((photo == m_shown.photo() && !m_shown.showsPreview()) || std::ranges::contains(m_filmstrip.photos(), photo))
            m_shared.redraw();
    if (m_shown.hasNews())
        m_shared.redraw();
}

void LargeView::askForThumbnails()
{
    std::vector<int> wanted{m_shown.photo()};
    for (const int step : {m_direction, 2 * m_direction, -m_direction})
        if (const std::optional<int> other = m_gallery.neighbour(step))
            wanted.push_back(*other);
    if (m_marked)
        wanted.push_back(m_marked->photo);
    std::ranges::copy_if(m_filmstrip.photos(), std::back_inserter(wanted), [&](int photo) { return !std::ranges::contains(wanted, photo); });
    m_thumbnails.want(std::move(wanted));
}

void LargeView::clickFilmstrip(float x)
{
    if (!m_is_open || m_filmstrip.wasDragged())
        return;
    if (const std::optional<int> clicked = m_filmstrip.photoAt(m_gallery, x))
        goTo(clicked, m_gallery.positionOf(*clicked) < m_gallery.positionOf(m_gallery.current()) ? -1 : 1);
}

void LargeView::pressFilmstrip(float x)
{
    if (m_is_open)
        m_filmstrip.press(x);
}

void LargeView::dragFilmstrip(float x)
{
    if (m_is_open && m_filmstrip.drag(m_gallery, x))
        m_shared.redraw();
}

bool LargeView::scrollFilmstrip(float distance)
{
    if (!m_is_open || !m_filmstrip.scroll(m_gallery, distance))
        return false;
    m_shared.redraw();
    return true;
}

bool LargeView::isUpright() const
{
    const Rml::Vector2i window = m_shared.ui.context().GetDimensions();
    return window.y > window.x;
}

float LargeView::filmHeight() const
{
    const common::GallerySettings & settings = m_shared.explorer.settings();
    if (const float height = isUpright() ? settings.filmstrip_height_upright : settings.filmstrip_height; height > 0.0f)
        return height;
    const float dp = m_shared.ui.context().GetDensityIndependentPixelRatio();
    if (m_shared.is_for_touch())
        return !isUpright() ? 65.0f : float(m_shared.ui.context().GetDimensions().x) < SMALLEST_TABLET * dp ? 70.0f : 120.0f;
    const float window = float(m_shared.ui.context().GetDimensions().y) / dp;
    return std::clamp(std::round(window * 0.1f / FILM_STEP) * FILM_STEP, 50.0f, 105.0f);
}

void LargeView::setFilmHeight(float height)
{
    if (!m_is_open || height == filmHeight())
        return;
    m_shared.explorer.setFilmstripHeight(isUpright(), height);
    m_shared.redraw();
}

void LargeView::forgetElements()
{
    m_document = nullptr;
    m_canvas = m_films = nullptr;
    m_filmstrip.detach();
    m_shown.detach();
    m_photo_map.detach();
}

void LargeView::findElements()
{
    Rml::ElementDocument & document = m_shared.ui.document();
    if (std::exchange(m_document, &document) == &document)
        return;
    m_canvas = document.GetElementById("large-photo");
    m_films = document.QuerySelector("#large .films");
    m_room_below = 0.0f;
    m_shown.attach(*m_canvas);
    m_photo_map.attach(*m_canvas->QuerySelector(".overview"));
    m_filmstrip.attach(*document.GetElementById("filmstrip"));
}

void LargeView::placeFilms()
{
    if (!m_films)
        return;
    float below = 0.0f;
    const Rml::Context & context = m_shared.ui.context();
    const float dp = context.GetDensityIndependentPixelRatio(), width = float(context.GetDimensions().x);
    if (isUpright() && width >= SMALLEST_TABLET * dp)
    {
        float room = float(context.GetDimensions().y) - m_document->GetElementById("large")->QuerySelector(".large-head")->GetOffsetHeight();
        for (int i = 0; i < m_films->GetNumChildren(); ++i)
            room -= m_films->GetChild(i)->IsVisible() ? m_films->GetChild(i)->GetOffsetHeight() : 0.0f;
        below = std::round(std::clamp((room - width / USUAL_SHAPE) / 3.0f, 0.0f, MOST_ROOM_BELOW * dp));
    }
    if (std::exchange(m_room_below, below) == below)
        return;
    m_films->SetProperty(Rml::PropertyId::PaddingBottom, Rml::Property(below, Rml::Unit::PX));
    m_document->UpdateDocument();
}

bool LargeView::showMarked()
{
    auto * picture = m_marked ? rmlui_dynamic_cast<ThumbnailElement *>(m_document->QuerySelector(".marked thumbnail")) : nullptr;
    if (!picture)
        return false;
    ThumbnailStore * store = m_thumbnails.storeOf(m_marked->photo, true);
    const ThumbnailStore::Slot * slot = store ? store->find(m_marked->photo) : nullptr;
    if (slot && slot->place)
        store->show(*picture, *slot);
    else
        picture->clear();
    return true;
}

bool LargeView::sync()
{
    if (!m_is_open)
        return false;
    findElements();
    m_filmstrip.fit(m_gallery);
    askForThumbnails();
    placeFilms();
    const Rml::Vector2f canvas = m_canvas->GetBox().GetSize().Round();
    m_view.setCanvas({int32_t(canvas.x), int32_t(canvas.y)});
    m_view.setPhotoSize(m_shown.measure(!m_is_key_held));
    const bool is_placed = m_shown.place();
    m_map.follow(m_view, PhotoMap::BOTTOM);
    m_photo_map.show(m_map, m_shown);
    const bool shows_marked = showMarked();
    return m_filmstrip.show(m_gallery, [this](int photo) { return m_thumbnails.storeOf(photo, true); }) || is_placed || shows_marked;
}

bool LargeView::isIdle() const
{
    return isShown() && m_pictures.isIdle() && m_shown.isIdle() && !m_view.isMoving();
}

void LargeView::describe(WindowContent & content) const
{
    content.is_large = m_is_open;
    content.film_height = filmHeight();
    if (m_is_open && m_marked)
    {
        content.marked_text = m_marked->text;
        content.marked_sign = m_marked->sign;
    }
    if (!m_is_open || m_shown.photo() < 0)
        return;
    const Texts & texts = m_shared.texts;
    const GalleryPhoto & shown = m_gallery.photos()[size_t(m_shown.photo())];
    content.large_name = shown.name;
    content.large_folder = folderLabel(shown.stamp.path.parent_path());
    content.large_path = core::toUtf8(shown.stamp.path.parent_path());
    content.filmstrip_shown = m_shared.explorer.settings().filmstrip_shown;
    content.large_position = texts("large.position", {{"number", texts.count(uint64_t(m_gallery.positionOf(m_shown.photo())) + 1)},
        {"count", texts.count(m_gallery.entries().size())}});
    content.rating = shown.mark.rating;
    content.large_edited = shown.is_edited;
    content.large_sign = m_shown.sign();
}
}
