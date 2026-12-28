#include <app/shown_photo.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <app/ui.h>
#include <logic/log_error.h>
#include <logic/messages.h>

namespace desktop
{
ShownPhoto::ShownPhoto(const Shared & shared, gpu::Graphics & graphics, const PreviewPictures & pictures, const KeptPhotos & kept,
    const ViewThumbnails & thumbnails, const View & view, Place place, std::function<void()> on_ready) :
    m_shared(shared),
    m_gallery(shared.gallery),
    m_graphics(graphics),
    m_pictures(pictures),
    m_kept(kept),
    m_thumbnails(thumbnails),
    m_view(view),
    m_place(place),
    m_rendered(shared, place.rendered, std::move(on_ready))
{
}

void ShownPhoto::attach(Rml::Element & area)
{
    m_whole_element = rmlui_dynamic_cast<PhotoElement *>(area.QuerySelector(".whole"));
    m_detail_element = rmlui_dynamic_cast<PhotoElement *>(area.QuerySelector(".detail"));
    m_thumbnail_element = rmlui_dynamic_cast<ThumbnailElement *>(area.QuerySelector("thumbnail"));
    m_thumbnail_place = {};
    const gpu::UiTexture & whole = m_graphics.picture(m_place.whole);
    const gpu::UiTexture & detail = m_graphics.picture(m_place.detail);
    m_whole_element->attach(whole, whole);
    m_detail_element->attach(detail, detail);
}

void ShownPhoto::detach()
{
    m_whole_element = m_detail_element = nullptr;
    m_thumbnail_element = nullptr;
}

const GalleryPhoto & ShownPhoto::info() const
{
    return m_gallery.photos()[size_t(m_photo)];
}

bool ShownPhoto::start(int photo)
{
    const int version = m_gallery.photos()[size_t(photo)].version;
    if (m_photo == photo && m_version == version)
        return false;
    m_photo = photo;
    m_version = version;
    m_shows_only_parts = false;
    restart();
    return true;
}

void ShownPhoto::restart()
{
    m_shown.reset();
    m_has_kept = false;
    m_has_whole = false;
    m_detail.reset();
    m_is_rendering = false;
    m_rendered.close();
}

void ShownPhoto::clear()
{
    m_photo = -1;
    restart();
    if (m_whole_element)
    {
        m_whole_element->place({});
        m_detail_element->place({});
        m_thumbnail_element->clear();
    }
    for (const gpu::PictureSide side : {m_place.whole, m_place.detail})
        if (const auto hidden = m_graphics.hide(side); !hidden)
            logError("The large photo was not hidden", hidden.error());
}

KeptPhotos::Wanted ShownPhoto::key(int photo) const
{
    const GalleryPhoto & other = m_gallery.photos()[size_t(photo)];
    return {other.stamp.path, other.version};
}

bool ShownPhoto::shouldBeKept() const
{
    return m_photo >= 0 && !m_shows_only_parts && (m_rendered.size() || m_kept.has(key(m_photo)));
}

void ShownPhoto::showOnlyParts()
{
    m_shows_only_parts = true;
    if (!m_has_kept)
        return;
    restart();
    if (const auto hidden = m_graphics.hide(m_place.whole); !hidden)
        logError("The large photo was not hidden", hidden.error());
}

bool ShownPhoto::hasPreview(int photo) const
{
    const GalleryPhoto & other = m_gallery.photos()[size_t(photo)];
    return !other.is_edited && !other.has_no_preview;
}

std::optional<PreviewPictures::Wanted> ShownPhoto::wanted(int photo) const
{
    if (!hasPreview(photo))
        return std::nullopt;
    const GalleryPhoto & other = m_gallery.photos()[size_t(photo)];
    const int32_t longest = m_limit.value_or(std::numeric_limits<int32_t>::max());
    if (!m_view.isFit())
        return PreviewPictures::Wanted{other.stamp.path, other.version, {longest, longest}};
    const Rml::Vector2i window = m_shared.ui.context().GetDimensions();
    return PreviewPictures::Wanted{other.stamp.path, other.version, {std::min(window.x, longest), std::min(window.y, longest)}};
}

PreviewPictures::Picture ShownPhoto::picture() const
{
    if (PreviewPictures::Picture kept = m_shows_only_parts ? nullptr : m_kept.find(key(m_photo)))
        return kept;
    const auto needed = wanted(m_photo);
    const auto * found = needed ? m_pictures.find(*needed) : nullptr;
    return found && *found ? **found : nullptr;
}

bool ShownPhoto::isPreviewMissing() const
{
    const auto needed = wanted(m_photo);
    if (!needed)
        return true;
    const auto * found = m_pictures.find(*needed);
    return found && !*found;
}

bool ShownPhoto::needsRendering() const
{
    const PreviewPictures::Picture stored = picture();
    if (!stored && isPreviewMissing())
        return true;
    return !m_view.isFit() && !m_limit && stored && !stored->isFullSize();
}

bool ShownPhoto::isFinal() const
{
    return showsRendered() || (m_shown && (m_view.isFit() || m_shown->isFullSize()));
}

bool ShownPhoto::hasNews() const
{
    if (m_photo < 0)
        return false;
    const PreviewPictures::Picture now = picture();
    return m_rendered.hasPicture() || (now && now != m_shown) || isPreviewMissing() != m_is_missing;
}

void ShownPhoto::dropRendered()
{
    m_rendered.take();
}

void ShownPhoto::take()
{
    m_is_missing = isPreviewMissing();
    const auto show = [this](gpu::Picture shown, gpu::PictureSide side) {
        const auto done = m_graphics.show(std::move(shown), side);
        if (!done)
            logError("The large photo was not shown", done.error());
        return done.has_value();
    };
    if (PreviewPictures::Picture now = picture(); now && now != m_shown && show(now->texture, m_place.whole))
    {
        m_shown = std::move(now);
        m_has_whole = false;
        m_has_kept = m_shown == m_kept.find(key(m_photo));
        if (m_has_kept && std::exchange(m_detail, std::nullopt))
            if (const auto hidden = m_graphics.hide(m_place.detail); !hidden)
                logError("The large photo was not hidden", hidden.error());
    }
    std::optional<FinishedPicture> made = m_rendered.take();
    if (!made || m_has_kept)
        return;
    const bool is_whole = made->render.region == model::Rect();
    if (!show(std::move(*made->picture), is_whole ? m_place.whole : m_place.detail))
        return;
    if (is_whole)
    {
        m_has_whole = true;
        m_whole_size = made->render.output_size;
    }
    else
        m_detail = made->render.region;
}

model::Size ShownPhoto::measure(bool may_render)
{
    m_is_rendering = may_render && needsRendering();
    if (m_is_rendering)
        m_rendered.open({info().stamp.path}, info().version);
    if (const std::optional<model::Size> size = m_rendered.size())
        return *size;
    if (m_shown)
        return m_shown->isFullSize() ? m_shown->texture->size() : m_shown->photo;
    const model::Size before = m_view.photo();
    ThumbnailStore * store = m_thumbnails.storeOf(m_photo, true);
    const ThumbnailStore::Slot * slot = store ? store->find(m_photo) : nullptr;
    if (!slot || !slot->place)
        return before.width > 0 ? before : m_view.canvas();
    // about as large as the photo before, so that the place stays while the zoom is on
    const double longest = std::max({before.width, before.height, m_view.canvas().width, m_view.canvas().height});
    const double scale = longest / std::max(slot->size.width, slot->size.height);
    return {std::max(1, int(std::lround(slot->size.width * scale))), std::max(1, int(std::lround(slot->size.height * scale)))};
}

std::optional<ShownPhoto::Whole> ShownPhoto::whole() const
{
    if (!m_shown && !m_has_whole)
        return std::nullopt;
    return Whole{&m_graphics.picture(m_place.whole), m_has_whole ? m_whole_size : model::Size()};
}

bool ShownPhoto::showThumbnail(ThumbnailElement & element) const
{
    ThumbnailStore * store = m_thumbnails.storeOf(m_photo, true);
    const ThumbnailStore::Slot * slot = store ? store->find(m_photo) : nullptr;
    if (!slot || !slot->place)
        return false;
    store->show(element, *slot);
    return true;
}

bool ShownPhoto::place()
{
    if (m_is_rendering && !m_view.isMoving())
    {
        m_rendered.request(m_view);
        m_has_rendered = true;
    }
    const PixelRect whole = m_view.place({});
    const bool has_picture = m_shown || m_has_whole;
    m_whole_element->place(has_picture ? outlineOf(whole) : PictureOutline());
    m_detail_element->place(m_detail && !showsWhole() ? outlineOf(m_view.place(*m_detail)) : PictureOutline());
    if (has_picture || !showThumbnail(*m_thumbnail_element))
    {
        m_thumbnail_element->clear();
        return false;
    }
    if (std::exchange(m_thumbnail_place, whole) == whole)
        return false;
    for (const auto & [property, value] : {std::pair(Rml::PropertyId::Left, whole.x), {Rml::PropertyId::Top, whole.y},
             {Rml::PropertyId::Width, whole.width}, {Rml::PropertyId::Height, whole.height}})
        m_thumbnail_element->SetProperty(property, Rml::Property(value, Rml::Unit::PX));
    return true;
}

bool ShownPhoto::isShown() const
{
    return m_photo >= 0 && (m_shown ? m_shown == picture() : isPreviewMissing() && m_thumbnails.storeOf(m_photo));
}

std::string ShownPhoto::sign() const
{
    if (isFinal() || (!isPreviewMissing() && m_view.isFit()))
        return {};
    const ThumbnailStore * store = m_thumbnails.storeOf(m_photo);
    const ThumbnailStore::Slot * slot = store ? store->find(m_photo) : nullptr;
    if (!slot || slot->place)
        return m_shared.texts("large.not_final");
    return m_shared.texts(slot->problem ? whyWithoutPicture(*slot->problem) : "gallery.unreadable");
}
}
