#include "app/large_view.h"

#include <algorithm>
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
    m_pictures(graphics.device(), shared.workspace.services().source, std::move(on_ready)),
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
    actions.add("large_first", {[this] { goTo(m_gallery.shown().front(), 1); }});
    actions.add("large_last", {[this] { goTo(m_gallery.shown().back(), -1); }});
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
    m_gallery.holdOrder();
    m_shared.redraw();
}

void LargeView::close()
{
    if (!std::exchange(m_is_open, false))
        return;
    m_photo = -1;
    m_reads_ahead = false;
    m_pictures.want({});
    m_shown.reset();
    m_near.clear();
    m_thumbnails->clear();
    if (m_picture_element)
        m_picture_element->fit({});
    if (m_thumbnail_element)
        m_thumbnail_element->clear();
    if (const auto hidden = m_graphics.hide(gpu::PictureSide::Large); !hidden)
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
        return std::ranges::contains(job.items, model::PhotoId{m_gallery.photos()[size_t(photo)].stamp.path}, &core::JobItem::photo);
    };
    const std::vector<int> & shown = m_gallery.shown();
    if (const auto changed = std::ranges::find_if(shown, is_changed); changed != shown.end() && !is_changed(m_gallery.current()))
        m_gallery.select(*changed);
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
    if (std::exchange(m_photo, current) != current)
        m_reads_ahead = false;
    std::vector<PreviewPictures::Wanted> pictures;
    if (hasPreview(current))
        pictures.push_back(wanted(current));
    if (const std::optional<int> next = m_gallery.neighbour(m_direction); next && m_reads_ahead && hasPreview(*next))
        pictures.push_back(wanted(*next));
    m_pictures.want(pictures);
    m_is_missing = isPreviewMissing();
}

void LargeView::painted()
{
    if (!m_is_open || m_reads_ahead || !isShown() || !system::hasSpareMemory())
        return;
    m_reads_ahead = true;
    prepare();
}

void LargeView::update()
{
    if (!m_is_open || m_list != m_gallery.listNumber() || m_photo < 0)
        return;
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

void LargeView::findElements()
{
    Rml::ElementDocument & document = m_shared.ui.document();
    if (std::exchange(m_document, &document) == &document)
        return;
    m_picture_element = rmlui_dynamic_cast<PhotoElement *>(document.QuerySelector("#large photo"));
    m_thumbnail_element = rmlui_dynamic_cast<ThumbnailElement *>(document.QuerySelector("#large .shown thumbnail"));
    const gpu::UiTexture & texture = m_graphics.picture(gpu::PictureSide::Large);
    m_picture_element->attach(texture, texture);
    m_filmstrip.attach(*document.GetElementById("filmstrip"));
}

bool LargeView::sync()
{
    if (!m_is_open)
        return false;
    findElements();
    m_filmstrip.fit(m_gallery);
    askForThumbnails();
    if (PreviewPictures::Picture now = picture(); now != m_shown)
    {
        m_shown = std::move(now);
        if (m_shown)
            if (const auto shown = m_graphics.show(m_shown, gpu::PictureSide::Large); !shown)
                logError("The large photo was not shown", shown.error());
    }
    m_picture_element->fit(m_shown ? m_shown->size() : model::Size(), true);
    ThumbnailStore * store = m_shown ? nullptr : storeOf(m_photo, true);
    const ThumbnailStore::Slot * slot = store ? store->find(m_photo) : nullptr;
    if (slot && slot->place)
        store->show(*m_thumbnail_element, *slot);
    else
        m_thumbnail_element->clear();
    return m_filmstrip.show(m_gallery, [this](int photo) { return storeOf(photo, true); });
}

bool LargeView::isShown() const
{
    return m_photo >= 0 && m_photo == m_gallery.current() && (m_shown ? m_shown == picture() :
        isPreviewMissing() && storeOf(m_photo));
}

bool LargeView::isIdle() const
{
    return isShown() && m_pictures.isIdle();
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
        {"count", texts.count(m_gallery.shown().size())}});
    content.rating = shown.mark.rating;
    content.large_edited = shown.is_edited;
    if (!isPreviewMissing())
        return;
    const ThumbnailStore * store = storeOf(m_photo);
    content.large_sign = texts(store && !store->find(m_photo)->place ? "gallery.unreadable" : "large.not_final");
}
}
