#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <model/render.h>
#include "gpu/graphics.h"
#include "logic/newest.h"
#include <logic/moving_size.h>
#include <logic/picture_requests.h>

namespace desktop
{
struct PictureRequest
{
    uint64_t number = 0; /// grows with every request
    uint64_t photo_number = 0;
    color::Geometry geometry;
    model::RenderRequest render;
};

struct FinishedPicture
{
    uint64_t number = 0;
    uint64_t photo_number = 0;
    color::Geometry geometry; /// of the image
    model::RenderRequest render; /// of the image
    model::Result<gpu::Picture> picture;
    std::optional<model::RenderStatistics> statistics;
    bool has_detail = true; /// false: the same request without may_be_unfinished gives a better one
    bool detail_skipped = false;
    bool fringes_missing = false; /// they should be corrected, but could not be measured
    std::optional<PictureTime> time;
};

/// The pictures of the renderer, as images of the graphics chip or as pixels in memory. Belongs to the main thread and
/// never blocks it.
class PictureSource
{
public:
    /// The function is called from any thread when a picture is ready.
    PictureSource(std::shared_ptr<model::Renderer> renderer, std::function<void()> on_ready,
        model::ViewId view = model::ViewId{1}, model::Priority priority = model::Priority::VisiblePreview);

    void request(PictureRequest request);
    /// A finished picture from before answers a new request, whose number it has.
    void reuse(FinishedPicture picture);
    /// For pictures that come from somewhere else, from any thread. Does nothing after the end of this object.
    std::function<void(FinishedPicture)> answers() const;
    /// The newest finished picture, once. Pictures never come in the wrong order, but some are left out.
    std::optional<FinishedPicture> take();
    bool hasPicture() const;
    /// How much its size matters. Known after the first one.
    PictureCost cost() const;
private:
    struct Results
    {
        Newest<FinishedPicture> newest;
        std::function<void()> on_ready;
        std::atomic<bool> in_memory = false;
        std::atomic<std::chrono::steady_clock::time_point> last_finished{};
    };

    std::shared_ptr<model::Renderer> m_renderer;
    model::ViewId m_view;
    model::Priority m_priority;
    std::shared_ptr<Results> m_results; /// a completion can come after the end of the window
};
}
