#pragma once

#include <functional>
#include <memory>
#include <optional>
#include "app/picture_source.h"
#include "logic/picture_requests.h"

namespace desktop
{
/// A small picture of the whole photo while only a part of it is on the screen. It waits until the renderer has nothing
/// better to do. Belongs to the main thread and never blocks it.
class WholePicture
{
public:
    /// The function is called from any thread when there is a picture.
    WholePicture(std::shared_ptr<model::Renderer> renderer, std::function<void()> on_ready);

    /// The request has the look of the photo. While a picture is on its way, its look is not asked for again.
    /// A rough one is so small that a slider hardly notices it.
    void request(uint64_t photo_number, const color::Geometry & geometry, model::Size photo, model::RenderRequest look,
        bool is_rough);
    static bool isRough(const model::RenderRequest & picture);
    std::optional<FinishedPicture> take();
    struct Newest
    {
        uint64_t photo_number = 0;
        color::Geometry geometry;
        model::RenderRequest render;
    };
    /// The last one that was taken, or null when it shows another photo.
    const Newest * newest(uint64_t photo_number) const;
    bool hasNewest(uint64_t photo_number, const model::RenderRequest & look, bool rough_is_enough) const;
    bool hasPicture() const;
    /// The last request has no picture yet, or nobody has taken it.
    bool isBusy() const;
private:
    PictureSource m_source;
    PictureRequests m_requests;
    uint64_t m_taken = 0;
    std::optional<Newest> m_newest;
};
}
