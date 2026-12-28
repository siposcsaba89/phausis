#include "app/large_view.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <utility>
#include <core/file_system.h>
#include "app/explorer.h"
#include "app/ui.h"
#include "logic/folder_tree.h"
#include "logic/log_error.h"
#include "system/system.h"

namespace desktop
{
LargeView::LargeView(const Shared & shared, gpu::Graphics & graphics, std::function<void()> on_ready) :
    m_shared(shared),
    m_gallery(shared.gallery),
    m_graphics(graphics),
    m_pictures(graphics.device(), shared.workspace.services().source, on_ready),
    m_rendered(shared, std::move(on_ready)),
    m_thumbnails(std::make_unique<ThumbnailStore>(graphics.thumbnails()))
{
}

LargeView::~LargeView()
{
    m_thumbnails->clear();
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
    m_gallery.holdOrder();
    m_shared.redraw();
}

void LargeView::close()
{
    if (!std::exchange(m_is_open, false))
        return;
    m_photo = -1;
    m_pictures.want({});
    startPhoto();
    m_near.clear();
    m_thumbnails->clear();
    if (m_picture_element)
    {
        m_picture_element->place({});
        m_detail_element->place({});
        m_thumbnail_element->clear();
    }
    for (const gpu::PictureSide side : {gpu::PictureSide::Large, gpu::PictureSide::LargeDetail})
        if (const auto hidden = m_graphics.hide(side); !hidden)
            logError("The large photo was not hidden", hidden.error());
    m_gallery.want({});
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

const GalleryPhoto & LargeView::photo() const
{
    return m_gallery.photos()[size_t(m_photo)];
}

bool LargeView::hasPreview(int photo) const
{
    const GalleryPhoto & other = m_gallery.photos()[size_t(photo)];
    return !other.is_edited && !other.has_no_preview;
}

PreviewPictures::Wanted LargeView::wanted(int photo) const
{
    const GalleryPhoto & other = m_gallery.photos()[size_t(photo)];
    if (!m_view.isFit())
        return {other.stamp.path, other.version, {std::numeric_limits<int32_t>::max(), std::numeric_limits<int32_t>::max()}};
    const Rml::Vector2i window = m_shared.ui.context().GetDimensions();
    return {other.stamp.path, other.version, {window.x, window.y}};
}

PreviewPictures::Picture LargeView::picture() const
{
    const auto * found = hasPreview(m_photo) ? m_pictures.find(wanted(m_photo)) : nullptr;
    return found && *found ? **found : nullptr;
}

bool LargeView::isPreviewMissing() const
{
    if (!hasPreview(m_photo))
        return true;
    const auto * found = m_pictures.find(wanted(m_photo));
    return found && !*found;
}

bool LargeView::needsRendering() const
{
    if (isPreviewMissing())
        return true;
    const PreviewPictures::Picture stored = picture();
    return !m_view.isFit() && stored && !stored->isFullSize();
}

bool LargeView::isFinal() const
{
    return showsRendered() || (m_shown && (m_view.isFit() || m_shown->isFullSize()));
}

void LargeView::startPhoto()
{
    m_reads_ahead = false;
    m_shown.reset();
    m_has_whole = false;
    m_detail.reset();
    m_rendered.close();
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
    if (m_is_open && is_set && m_shared.explorer.settings().next_after_mark)
        goTo(m_gallery.neighbour(1), 1);
}

ThumbnailStore * LargeView::storeOf(int photo, bool with_old) const
{
    const int version = m_gallery.photos()[size_t(photo)].version;
    ThumbnailStore & grid = m_shared.ui.gallery().thumbnails();
    for (ThumbnailStore * store : {m_thumbnails.get(), &grid})
        if (const ThumbnailStore::Slot * slot = store->find(photo); slot && slot->version == version)
            return store;
    if (with_old)
        for (ThumbnailStore * store : {m_thumbnails.get(), &grid})
            if (store->find(photo))
                return store;
    return nullptr;
}

void LargeView::prepare()
{
    if (!m_is_open)
        return;
    const int current = m_gallery.current();
    if (!m_shared.is_in_gallery() || m_list != m_gallery.listNumber() || m_gallery.positionOf(current) < 0)
        return close();
    const int version = m_gallery.photos()[size_t(current)].version;
    const bool is_same = m_photo == current && m_version == version;
    m_photo = current;
    m_version = version;
    if (!is_same)
        startPhoto();
    askForPreviews();
    m_is_missing = isPreviewMissing();
    takePictures();
}

void LargeView::askForPreviews()
{
    std::vector<PreviewPictures::Wanted> pictures;
    if (hasPreview(m_photo))
        pictures.push_back(wanted(m_photo));
    if (const std::optional<int> next = m_gallery.neighbour(m_direction); next && m_reads_ahead && hasPreview(*next))
        pictures.push_back(wanted(*next));
    m_pictures.want(pictures);
}

void LargeView::takePictures()
{
    const auto show = [this](gpu::Picture shown, gpu::PictureSide side) {
        const auto done = m_graphics.show(std::move(shown), side);
        if (!done)
            logError("The large photo was not shown", done.error());
        return done.has_value();
    };
    if (PreviewPictures::Picture now = picture(); now && now != m_shown && show(now->texture, gpu::PictureSide::Large))
    {
        m_shown = std::move(now);
        m_has_whole = false;
    }
    std::optional<FinishedPicture> made = m_rendered.take();
    if (!made)
        return;
    const bool is_whole = made->render.region == model::Rect();
    if (!show(std::move(*made->picture), is_whole ? gpu::PictureSide::Large : gpu::PictureSide::LargeDetail))
        return;
    if (is_whole)
        m_has_whole = true;
    else
        m_detail = made->render.region;
}

void LargeView::painted()
{
    if (!m_is_open || m_reads_ahead || !isShown() || !system::hasSpareMemory())
        return;
    m_reads_ahead = true;
    askForPreviews();
}

void LargeView::update()
{
    if (!m_is_open)
        m_rendered.take();
    if (!m_is_open || m_list != m_gallery.listNumber() || m_photo < 0)
        return;
    if (m_rendered.hasPicture())
        m_shared.redraw();
    takeThumbnails();
    if (const PreviewPictures::Picture now = picture(); (now && now != m_shown) || isPreviewMissing() != m_is_missing)
        m_shared.redraw();
}

void LargeView::askForThumbnails()
{
    m_near = {m_photo};
    for (const int step : {m_direction, 2 * m_direction, -m_direction})
        if (const std::optional<int> other = m_gallery.neighbour(step))
            m_near.push_back(*other);
    std::ranges::copy_if(m_filmstrip.photos(), std::back_inserter(m_near),
        [this](int photo) { return !std::ranges::contains(m_near, photo); });
    m_thumbnails->keepOnly(m_near);
    std::vector<int> missing;
    std::ranges::copy_if(m_near, std::back_inserter(missing), [this](int photo) { return !storeOf(photo); });
    m_gallery.want(std::move(missing));
}

void LargeView::clickFilmstrip(float x)
{
    if (!m_is_open)
        return;
    if (const std::optional<int> clicked = m_filmstrip.photoAt(m_gallery, x))
        goTo(clicked, m_gallery.positionOf(*clicked) < m_gallery.positionOf(m_gallery.current()) ? -1 : 1);
}

void LargeView::takeThumbnails()
{
    if (!m_gallery.hasThumbnails())
        return;
    for (ThumbnailResult & result : m_gallery.takeThumbnails(std::numeric_limits<size_t>::max()))
    {
        if (!std::ranges::contains(m_near, result.id.photo))
            continue;
        m_thumbnails->put(result.id.photo, result.id.version,
            result.thumbnail ? std::optional(std::move(*result.thumbnail)) : std::nullopt);
        if ((result.id.photo == m_photo && !m_shown) || std::ranges::contains(m_filmstrip.photos(), result.id.photo))
            m_shared.redraw();
    }
}

void LargeView::forgetElements()
{
    m_document = nullptr;
    m_canvas = nullptr;
    m_picture_element = m_detail_element = nullptr;
    m_thumbnail_element = nullptr;
}

void LargeView::findElements()
{
    Rml::ElementDocument & document = m_shared.ui.document();
    if (std::exchange(m_document, &document) == &document)
        return;
    m_picture_element = rmlui_dynamic_cast<PhotoElement *>(document.QuerySelector("#large-photo .whole"));
    m_thumbnail_element = rmlui_dynamic_cast<ThumbnailElement *>(document.QuerySelector("#large-photo thumbnail"));
    m_canvas = document.GetElementById("large-photo");
    m_detail_element = rmlui_dynamic_cast<PhotoElement *>(document.QuerySelector("#large-photo .detail"));
    m_thumbnail_place = {};
    const gpu::UiTexture & whole = m_graphics.picture(gpu::PictureSide::Large);
    const gpu::UiTexture & detail = m_graphics.picture(gpu::PictureSide::LargeDetail);
    m_picture_element->attach(whole, whole);
    m_detail_element->attach(detail, detail);
    m_filmstrip.attach(*document.GetElementById("filmstrip"));
}

bool LargeView::sync()
{
    if (!m_is_open)
        return false;
    findElements();
    m_filmstrip.fit(m_gallery);
    askForThumbnails();
    const Rml::Vector2f canvas = m_canvas->GetBox().GetSize().Round();
    m_view.setCanvas({int32_t(canvas.x), int32_t(canvas.y)});
    const bool is_rendering = needsRendering() && !m_is_key_held;
    if (is_rendering)
        m_rendered.open({photo().stamp.path}, photo().version);
    m_view.setPhotoSize(photoSize());
    if (is_rendering && !m_view.isMoving())
    {
        m_rendered.request(m_view);
        m_has_rendered = true;
    }
    const bool is_placed = place();
    return m_filmstrip.show(m_gallery, [this](int photo) { return storeOf(photo, true); }) || is_placed;
}

model::Size LargeView::photoSize() const
{
    if (const std::optional<model::Size> size = m_rendered.size())
        return *size;
    if (m_shown)
        return m_shown->isFullSize() ? m_shown->texture->size() : m_shown->photo;
    const model::Size before = m_view.photo();
    ThumbnailStore * store = storeOf(m_photo, true);
    const ThumbnailStore::Slot * slot = store ? store->find(m_photo) : nullptr;
    if (!slot || !slot->place)
        return before.width > 0 ? before : m_view.canvas();
    // about as large as the photo before, so that the place stays while the zoom is on
    const double longest = std::max({before.width, before.height, m_view.canvas().width, m_view.canvas().height});
    const double scale = longest / std::max(slot->size.width, slot->size.height);
    return {std::max(1, int(std::lround(slot->size.width * scale))), std::max(1, int(std::lround(slot->size.height * scale)))};
}

bool LargeView::place()
{
    const PixelRect whole = m_view.place({});
    const bool has_picture = m_shown || m_has_whole;
    m_picture_element->place(has_picture ? outlineOf(whole) : PictureOutline());
    m_detail_element->place(m_detail && !showsWhole() ? outlineOf(m_view.place(*m_detail)) : PictureOutline());
    ThumbnailStore * store = has_picture ? nullptr : storeOf(m_photo, true);
    const ThumbnailStore::Slot * slot = store ? store->find(m_photo) : nullptr;
    if (!slot || !slot->place)
    {
        m_thumbnail_element->clear();
        return false;
    }
    store->show(*m_thumbnail_element, *slot);
    if (std::exchange(m_thumbnail_place, whole) == whole)
        return false;
    for (const auto & [property, value] : {std::pair(Rml::PropertyId::Left, whole.x), {Rml::PropertyId::Top, whole.y},
             {Rml::PropertyId::Width, whole.width}, {Rml::PropertyId::Height, whole.height}})
        m_thumbnail_element->SetProperty(property, Rml::Property(value, Rml::Unit::PX));
    return true;
}

bool LargeView::isShown() const
{
    return m_photo >= 0 && m_photo == m_gallery.current() && (m_shown ? m_shown == picture() :
        isPreviewMissing() && storeOf(m_photo));
}

bool LargeView::isIdle() const
{
    return isShown() && m_pictures.isIdle() && m_rendered.isIdle() && !m_view.isMoving();
}

void LargeView::describe(WindowContent & content) const
{
    content.is_large = m_is_open;
    if (!m_is_open || m_photo < 0)
        return;
    const Texts & texts = m_shared.texts;
    const GalleryPhoto & shown = photo();
    content.large_name = shown.name;
    content.large_folder = folderLabel(shown.stamp.path.parent_path());
    content.large_path = core::toUtf8(shown.stamp.path.parent_path());
    content.filmstrip_shown = m_shared.explorer.settings().filmstrip_shown;
    content.large_position = texts("large.position", {{"number", texts.count(uint64_t(m_gallery.positionOf(m_photo)) + 1)},
        {"count", texts.count(m_gallery.entries().size())}});
    content.rating = shown.mark.rating;
    content.large_edited = shown.is_edited;
    if (isFinal() || (!isPreviewMissing() && m_view.isFit()))
        return;
    const ThumbnailStore * store = storeOf(m_photo);
    content.large_sign = texts(store && !store->find(m_photo)->place ? "gallery.unreadable" : "large.not_final");
}
}
