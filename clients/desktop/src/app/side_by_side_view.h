#pragma once

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>
#include <app/kept_photos.h>
#include <app/large_view.h>
#include <app/mark_tasks.h>
#include <app/part.h>
#include <app/photo_map.h>
#include <app/preview_pictures.h>
#include <app/shown_photo.h>
#include <app/view_thumbnails.h>
#include <gpu/graphics.h>
#include <logic/gallery.h>
#include <logic/side_by_side.h>

namespace desktop
{
/// Photos of the gallery next to each other over the whole window. The active one is the current and only selected photo of the gallery, so
/// that no action can reach another one. The order of the gallery stands still meanwhile.
class SideBySideView final : public Part
{
public:
    /// The function is called from another thread when update() has something to do.
    SideBySideView(const Shared & shared, gpu::Graphics & graphics, LargeView & large, MarkTasks & marks, OverviewMap & map,
        std::function<void()> on_ready);

    void addActions(Actions & actions) override;
    void describe(WindowContent & content) const override;
    void update() override;
    /// The window has a new document.
    void forgetElements();
    /// Gives back the photo that is kept for the next step.
    void dropNext();

    /// The selected photos, or those of the group of the current one. Otherwise a notice tells what is possible.
    void open();
    /// To the gallery or to the large view, wherever it was opened.
    void close();
    /// To what the window shows now.
    void leave();
    bool isOpen() const { return m_photos.isOpen(); }
    /// Leaves when the photos have gone, and asks for the pictures. Before the elements are updated.
    void prepare();
    /// Puts the pictures into the elements. After they were updated. True when they have to be updated again.
    bool sync();

    /// The view that the user moves. The others follow it.
    View & view() { return m_photos.views().leader(); }
    const View & view() const { return m_photos.views().leader(); }
    /// The user moves the active photo.
    void leadActive() { m_photos.views().lead(m_photos.activePlace()); }
    /// From pixels of the window to those of its area.
    model::Point onActive(model::Point point) const;
    /// In pixels of the window, like the next one. False beside the pictures.
    bool press(model::Point point);
    void zoomBy(double factor, model::Point point);
    /// Nothing when the name was pressed.
    std::optional<model::Point> onPressed(model::Point point) const;
    bool zoomToArea(const PixelRect & area, float smallest_side);
    void pinch(double factor, model::Point from, model::Point to);
    /// Where it was pressed: makes the photo the active one, or shows it at 100 % there when it was already.
    void click();
    /// A button of one of the photos in a layout where each has its own.
    void pressButton(std::string_view name, const Rml::Element & button, float x);
    void openMenu(model::Point place);
    void openMenuByKey();
    /// Nothing is rendered while the user runs through the photos.
    void holdKey(bool is_held);

    const SideBySide & photos() const { return m_photos; }
    const ShownPhoto & picture(size_t place) const { return m_places[place].photo; }
    Rml::Element * elementOf(size_t place) const { return m_places[place].root; }
    /// Nothing is loading.
    bool isIdle() const;
    /// The renderer was asked for a photo of this view since forgetRendered().
    bool hasRendered() const;
    void forgetRendered();
    /// Instead of the real one, for tests.
    void assumeFreeMemory(std::optional<uint64_t> bytes) { m_assumed_memory = bytes; }
private:
    struct Place
    {
        ShownPhoto photo;
        PhotoMap map = {}; /// visible over the active photo
        Rml::Element * root = nullptr;
        Rml::Element * area = nullptr; /// for the picture
        Rml::Element * name = nullptr;
        Rml::Element * stars = nullptr;
        Rml::Element * sign = nullptr;
        std::string shown_name = {};
        std::string shown_sign = {};
        int rating = 0;
    };

    void end(bool returns);
    /// After the photos of the gallery have changed.
    void followGallery();
    std::vector<int> chosen() const;
    void activate(size_t place);
    void exchange(int direction);
    void takeOut();
    void toggleZoom(size_t place, model::Point point);
    /// Before the zoom leaves the whole photo.
    void limitPictures();
    void askForPreviews();
    uint64_t freeMemory() const;
    /// Whether these photos fit into the graphics memory. Those that are there already count as if they were not.
    bool canKeep(const std::vector<KeptPhotos::Wanted> & photos) const;
    /// Asked early, so that the renderer does not give the photos back and load them again. It does this after the visible pictures.
    void keepWhole();
    /// The photo that Up or Down brings next, after the shown ones are finished.
    std::optional<KeptPhotos::Wanted> nextToKeep(std::vector<KeptPhotos::Wanted> shown) const;
    std::vector<KeptPhotos::Wanted> keptAndShown() const;
    /// When the graphics memory got short.
    void dropKept();
    void findElements();
    bool showCaption(size_t place);
    std::optional<size_t> placeAt(model::Point point) const;
    model::Point onCanvas(size_t place, model::Point point) const;
    void showStarMenu(int photo, model::Point place);

    const Shared & m_shared;
    Gallery & m_gallery;
    gpu::Graphics & m_graphics;
    LargeView & m_large;
    MarkTasks & m_marks;
    OverviewMap & m_map;
    SideBySide m_photos;
    PreviewPictures m_pictures;
    KeptPhotos m_kept;
    ViewThumbnails m_thumbnails;
    std::array<Place, SideBySide::PLACES> m_places;
    uint64_t m_list = 0;
    int m_direction = 1; /// of the last Up or Down
    bool m_was_large = false;
    std::vector<int> m_selected; /// before it was opened
    bool m_is_key_held = false;
    std::optional<uint64_t> m_assumed_memory;
    size_t m_pressed_place = 0;
    std::optional<model::Point> m_pressed; /// in the picture area. Empty: on the name
    Rml::ElementDocument * m_document = nullptr;
};
}
