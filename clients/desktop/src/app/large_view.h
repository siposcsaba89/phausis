#pragma once

#include <functional>
#include <optional>
#include "app/filmstrip.h"
#include "app/part.h"
#include "app/preview_pictures.h"
#include <app/photo_map.h>
#include <app/shown_photo.h>
#include <app/kept_photos.h>
#include <app/view_thumbnails.h>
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
    LargeView(const Shared & shared, gpu::Graphics & graphics, OverviewMap & map, std::function<void()> on_ready);

    void addActions(Actions & actions) override;
    void describe(WindowContent & content) const override;
    void update() override;
    std::optional<core::Time> nextDeadline() const override;
    /// The window has a new document.
    void forgetElements();
    /// Gives back the preview of the next photo.
    void dropPrepared();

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
    /// Dragging and scrolling it leaves the large photo as it is.
    void pressFilmstrip(float x);
    void dragFilmstrip(float x);
    void releaseFilmstrip() { m_filmstrip.release(); }
    bool scrollFilmstrip(float distance);
    /// To the right.
    void turnWheelOnFilmstrip(float steps) { scrollFilmstrip(steps * PHOTOS_FOR_STEP * m_filmstrip.cellWidth()); }
    /// At 100 %, for this direction of the window.
    void setFilmHeight(float height);
    View & view() { return m_view; }
    const View & view() const { return m_view; }
    model::Point onCanvas(model::Point point) const;
    /// In pixels of the window, like the next one.
    void press(model::Point point);
    /// Where it was pressed. 100 % there or the whole photo.
    void click();
    void zoomBy(double factor, model::Point point);
    void pinch(double factor, model::Point from, model::Point to);
    /// Nothing is rendered while the user runs through the photos.
    void holdKey(bool is_held);
    /// The shown photo is getting this mark, so the next one can come.
    void marked(const core::MarkPatch & patch);
    /// False for the second tap of a double tap on a mark, when the first one has brought this photo.
    bool takesTap(double pressed_at) const;
    /// The renderer was asked for a photo of this view since forgetRendered().
    bool hasRendered() const { return m_shown.hasRendered(); }
    void forgetRendered() { m_shown.forgetRendered(); }
    const Filmstrip & filmstrip() const { return m_filmstrip; }
    /// The frame is on the screen, so there is time for the next photo.
    void painted();
    /// Goes to the photo that Ctrl+Z or Ctrl+Y has changed.
    void showChanged(const core::Job & job);

    /// The picture on the screen is the one that stays.
    bool isShown() const { return m_shown.isShown() && m_shown.photo() == m_gallery.current(); }
    /// Nothing is loading, also not the next photo.
    bool isIdle() const;
    /// The picture stored in the file is on the screen, not only the thumbnail.
    bool showsPreview() const { return m_shown.showsPreview(); }
    /// What is visible comes from the renderer.
    bool showsRendered() const { return m_shown.showsRendered(); }
private:
    static constexpr float PHOTOS_FOR_STEP = 1.5f;

    void askForPreviews();
    /// Only while it is zoomed in, so that nothing more is rendered for photos that the user passes.
    void keepWhole();
    void toggleZoom(model::Point point);
    void goTo(std::optional<int> photo, int direction);
    bool showMarked();
    void askForThumbnails();
    void findElements();
    /// In an upright window for fingers the filmstrip and the marks lie higher. Their place does not depend on the photo, so that
    /// a star stays under the finger.
    void placeFilms();
    bool isUpright() const;
    /// At 100 %.
    float filmHeight() const;

    const Shared & m_shared;
    Gallery & m_gallery;
    gpu::Graphics & m_graphics;
    PreviewPictures m_pictures;
    KeptPhotos m_kept;
    ViewThumbnails m_thumbnails;
    View m_view;
    ShownPhoto m_shown;
    OverviewMap & m_map;
    PhotoMap m_photo_map;
    struct Marked
    {
        int photo = -1;
        std::string text;
        std::string sign;
        core::Time until;
    };
    std::optional<Marked> m_marked; /// stays visible for a moment in a layout for fingers
    std::optional<double> m_came_at; /// this photo after a mark, in milliseconds
    model::Point m_pressed;
    bool m_is_key_held = false;
    bool m_is_open = false;
    uint64_t m_list = 0;
    int m_direction = 1;
    bool m_reads_ahead = false;
    Rml::ElementDocument * m_document = nullptr;
    Rml::Element * m_canvas = nullptr;
    Rml::Element * m_films = nullptr; /// only in the layout for fingers
    float m_room_below = 0.0f;
    Filmstrip m_filmstrip;
};
}
