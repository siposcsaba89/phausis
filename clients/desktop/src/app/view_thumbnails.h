#pragma once

#include <vector>
#include <app/thumbnail_store.h>
#include <app/ui.h>
#include <logic/gallery.h>

namespace desktop
{
/// The thumbnails for a view over the grid of the gallery: its own, and those that the grid still has.
class ViewThumbnails
{
public:
    ViewThumbnails(Gallery & gallery, Ui & ui, gpu::ThumbnailAtlas & atlas);
    ~ViewThumbnails();

    /// The most important first. Asks the gallery for the missing ones and drops all others.
    void want(std::vector<int> photos);
    /// Takes those that have arrived and returns their photos.
    std::vector<int> take();
    void clear();
    /// Null when the thumbnail was not loaded. The old one is of the photo before its last edit.
    ThumbnailStore * storeOf(int photo, bool with_old = false) const;
private:
    Gallery & m_gallery;
    Ui & m_ui;
    mutable ThumbnailStore m_store;
    std::vector<int> m_wanted;
};
}
