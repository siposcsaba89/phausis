#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <vector>
#include "app/filmstrip.h"
#include "app/part.h"
#include "app/photo_element.h"
#include "app/preview_pictures.h"
#include "app/rendered_photo.h"
#include "app/thumbnail_store.h"
#include "gpu/graphics.h"
#include "logic/gallery.h"
#include "logic/view.h"

namespace desktop
{
/// The current photo of the gallery over the whole window. The order of the gallery stands still while it is open.
class LargeView final : public Part
{
public:
    /// The function is called from another thread when update() has something to do.
    LargeView(const Shared & shared, gpu::Graphics & graphics, std::function<void()> on_ready);
    ~LargeView() override;

    void addActions(Actions & actions) override;
    void describe(WindowContent & content) const override;
    void update() override;
    /// The window has a new document.
    void forgetElements();

    /// Does nothing without a current photo.
    void open();
    void close();
    bool isOpen() const { return m_is_open; }
    /// Closes when the photo has gone, and asks for the pictures. Before the elements are updated.
    void prepare();
    /// Puts the pictures into the elements. After they were updated. True when they have to be updated again.
    bool sync();
    /// Goes to the photo at this place of the filmstrip.
    void clickFilmstrip(float x);
    View & view() { return m_view; }
    const View & view() const { return m_view; }
    /// In pixels of the window, like the next one.
    void press(model::Point point);
    /// Where it was pressed. 100 % there or the whole photo.
    void click();
    void zoomBy(double factor, model::Point point);
    /// Nothing is rendered while the user runs through the photos.
    void holdKey(bool is_held);
    /// The shown photo is getting this mark, so the next one can come.
    void marked(const core::MarkPatch & patch);
    /// The renderer was asked for a photo of this view since forgetRendered().
    bool hasRendered() const { return m_has_rendered; }
    void forgetRendered() { m_has_rendered = false; }
    const Filmstrip & filmstrip() const { return m_filmstrip; }
    /// The frame is on the screen, so there is time for the next photo.
    void painted();
    /// Goes to the photo that Ctrl+Z or Ctrl+Y has changed.
    void showChanged(const core::Job & job);

    /// The picture on the screen is the one that stays.
    bool isShown() const;
    /// Nothing is loading, also not the next photo.
    bool isIdle() const;
    /// The picture stored in the file is on the screen, not only the thumbnail.
    bool showsPreview() const { return m_shown != nullptr; }
    /// What is visible comes from the renderer.
    bool showsRendered() const { return showsWhole() ? m_has_whole : m_detail.has_value(); }
private:
    const GalleryPhoto & photo() const;
    bool hasPreview(int photo) const;
    PreviewPictures::Wanted wanted(int photo) const;
    /// Null without a preview or while it is loading.
    PreviewPictures::Picture picture() const;
    bool isPreviewMissing() const;
    /// The picture in the file does not exist, is outdated or too small for the zoom.
    bool needsRendering() const;
    /// The visible picture is as sharp as it gets.
    bool isFinal() const;
    /// Also when a photo with fewer pixels than the window is not at fit.
    bool showsWhole() const { return m_view.region() == model::Rect(); }
    void startPhoto();
    void askForPreviews();
    void takePictures();
    model::Size photoSize() const;
    /// True when an element has to be updated again.
    bool place();
    void toggleZoom(model::Point point);
    model::Point onCanvas(model::Point point) const;
    void goTo(std::optional<int> photo, int direction);
    void takeThumbnails();
    void askForThumbnails();
    /// In this view or in the grid. Null when it was not loaded.
    ThumbnailStore * storeOf(int photo, bool with_old = false) const;
    void findElements();

    const Shared & m_shared;
    Gallery & m_gallery;
    gpu::Graphics & m_graphics;
    PreviewPictures m_pictures;
    RenderedPhoto m_rendered;
    View m_view;
    model::Point m_pressed;
    bool m_is_key_held = false;
    bool m_has_rendered = false;
    std::unique_ptr<ThumbnailStore> m_thumbnails;
    bool m_is_open = false;
    uint64_t m_list = 0;
    int m_photo = -1;
    int m_version = 0;
    int m_direction = 1;
    bool m_reads_ahead = false;
    std::vector<int> m_near; /// photos whose thumbnails are kept, the most important first
    PreviewPictures::Picture m_shown;
    bool m_has_whole = false; /// from the renderer
    std::optional<model::Rect> m_detail; /// the part of the photo that the renderer has made while it is zoomed in
    bool m_is_missing = false; /// as the window tells it
    Rml::ElementDocument * m_document = nullptr;
    Rml::Element * m_canvas = nullptr;
    PhotoElement * m_picture_element = nullptr;
    PhotoElement * m_detail_element = nullptr;
    ThumbnailElement * m_thumbnail_element = nullptr;
    PixelRect m_thumbnail_place;
    Filmstrip m_filmstrip;
};
}
