#pragma once

#include <functional>
#include <optional>
#include <string>
#include <RmlUi/Core/Element.h>
#include <app/kept_photos.h>
#include <app/part.h>
#include <app/photo_element.h>
#include <app/preview_pictures.h>
#include <app/thumbnail_element.h>
#include <app/rendered_photo.h>
#include <app/view_thumbnails.h>
#include <gpu/graphics.h>
#include <logic/gallery.h>
#include <logic/view.h>

namespace desktop
{
/// One photo of the gallery in an area of the window: its thumbnail, then the picture stored in the file, and one from the renderer when that is
/// missing, outdated or too small for the zoom. That one shows the visible part until the whole photo is kept.
class ShownPhoto
{
public:
    /// Each one that is visible at the same time needs others.
    struct Place
    {
        gpu::PictureSide whole;
        gpu::PictureSide detail;
        model::ViewId rendered;
    };

    /// The owner asks for the stored pictures and changes the view. The function is called from another thread when hasNews() can be true.
    ShownPhoto(const Shared & shared, gpu::Graphics & graphics, const PreviewPictures & pictures, const KeptPhotos & kept,
        const ViewThumbnails & thumbnails, const View & view, Place place, std::function<void()> on_ready);

    /// The area has a thumbnail and two photo elements, whole and detail.
    void attach(Rml::Element & area);
    /// The elements are gone.
    void detach();
    /// True when it starts again, for another photo or another version of it.
    bool start(int photo);
    /// Gives back the memory.
    void clear();
    /// -1 for none.
    int photo() const { return m_photo; }
    /// The stored picture that this view needs of a photo. Nothing when the photo has none that can be shown.
    std::optional<PreviewPictures::Wanted> wanted(int photo) const;
    /// No stored picture gets a longer side, and none is replaced by the renderer because it is small. Nothing: all pixels.
    void limit(std::optional<int32_t> side) { m_limit = side; }

    KeptPhotos::Wanted key(int photo) const;
    /// The renderer has to make its pictures, so all of it is worth keeping.
    bool shouldBeKept() const;
    /// Until it starts again, the renderer only makes the visible part. The owner drops the kept photo.
    void showOnlyParts();

    /// Something for take() has come.
    bool hasNews() const;
    void take();
    /// A picture that has come after clear().
    void dropRendered();
    /// Of the photo for the view. When it is allowed, the renderer starts if it is needed.
    model::Size measure(bool may_render);
    /// After the view has its size. True when the elements have to be updated again.
    bool place();

    struct Whole
    {
        const gpu::UiTexture * texture;
        model::Size pixels; /// of a texture without smaller levels, otherwise empty
    };
    /// The picture of the whole photo, when there is one.
    std::optional<Whole> whole() const;
    /// False without one.
    bool showThumbnail(ThumbnailElement & element) const;

    /// The picture on the screen is the one that stays.
    bool isShown() const;
    bool isIdle() const { return isShown() && m_rendered.isIdle(); }
    bool showsPreview() const { return m_shown != nullptr; }
    /// What is visible comes from the renderer.
    bool showsRendered() const { return m_has_kept || (showsWhole() ? m_has_whole : m_detail.has_value()); }
    /// It is rendered as a whole, once for every zoom and place.
    bool showsKept() const { return m_has_kept; }
    /// Why the picture is not the final one, or empty.
    std::string sign() const;
    /// The renderer was asked for a photo since forgetRendered().
    bool hasRendered() const { return m_has_rendered; }
    void forgetRendered() { m_has_rendered = false; }
private:
    const GalleryPhoto & info() const;
    void restart();
    bool hasPreview(int photo) const;
    /// The kept one, otherwise the stored one. Null without one or while it is loading.
    PreviewPictures::Picture picture() const;
    bool isPreviewMissing() const;
    bool needsRendering() const;
    /// The visible picture is as sharp as it gets.
    bool isFinal() const;
    /// Also when a photo with fewer pixels than the area is not at fit.
    bool showsWhole() const { return m_view.region() == model::Rect(); }

    const Shared & m_shared;
    const Gallery & m_gallery;
    gpu::Graphics & m_graphics;
    const PreviewPictures & m_pictures;
    const KeptPhotos & m_kept;
    const ViewThumbnails & m_thumbnails;
    const View & m_view;
    const Place m_place;
    RenderedPhoto m_rendered;
    int m_photo = -1;
    int m_version = 0;
    std::optional<int32_t> m_limit;
    PreviewPictures::Picture m_shown;
    bool m_has_kept = false; /// it is the shown one
    bool m_shows_only_parts = false;
    bool m_has_whole = false; /// from the renderer
    model::Size m_whole_size; /// of the one from the renderer
    std::optional<model::Rect> m_detail; /// the part of the photo that the renderer has made while it is zoomed in
    bool m_is_missing = false; /// as the window tells it
    bool m_is_rendering = false;
    bool m_has_rendered = false;
    PhotoElement * m_whole_element = nullptr;
    PhotoElement * m_detail_element = nullptr;
    ThumbnailElement * m_thumbnail_element = nullptr;
    PixelRect m_thumbnail_place;
};
}
