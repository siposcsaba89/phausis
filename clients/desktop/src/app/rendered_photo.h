#pragma once

#include <functional>
#include <optional>
#include "app/alive.h"
#include "app/part.h"
#include "app/picture_source.h"
#include "logic/picture_requests.h"
#include "logic/view.h"

namespace desktop
{
/// Pictures of a photo of the gallery from the renderer, with its saved edits. Belongs to the main thread and never blocks it.
class RenderedPhoto
{
public:
    /// The function is called from any thread when there is a picture.
    RenderedPhoto(const Shared & shared, std::function<void()> on_ready);

    /// Loads its edits, unless it is the same one. The version grows with every edit.
    void open(const model::PhotoId & photo, int version);
    void close();
    /// Of the finished image. Empty until the edits are there.
    std::optional<model::Size> size() const;
    /// The part of the photo that the view shows. Does nothing for the same one, and before the size is known.
    void request(const View & view);
    /// The newest picture of the open photo, once. It can still be followed by a better one.
    std::optional<FinishedPicture> take();
    bool hasPicture() const;
    /// Nothing is on its way.
    bool isIdle() const;
    /// The photo cannot be rendered.
    bool hasFailed() const { return m_has_failed; }
private:
    struct Opened
    {
        color::Geometry geometry;
        model::Size size;
        model::RenderRequest look;
    };
    struct Key
    {
        model::PhotoId photo;
        int version = 0;
    };

    const Shared & m_shared;
    Alive m_alive;
    PictureSource m_source;
    PictureRequests m_requests;
    PictureRequest m_asked; /// the last one
    std::optional<Key> m_key;
    std::optional<Opened> m_opened;
    uint64_t m_number = 0; /// of the photo
    uint64_t m_taken = 0;
    bool m_has_failed = false;
};
}
