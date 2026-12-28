#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <model/photo.h>
#include <model/render.h>

namespace render
{
class Display;
class Scheduler;

struct RendererOptions
{
    /// Graphics memory in bytes for photos that are kept although no request needs them. The photo of the newest
    /// visible preview stays in any case.
    size_t photo_memory = size_t(256) << 20;
    /// For compiled kernels. Not set: the cache folder of the user. An empty path: they are not stored.
    std::optional<std::filesystem::path> kernel_cache;
    /// The renderer works on the device of the window, and requests with for_window get images of the window. Null: it
    /// has its own device, and all pictures come as pixels.
    std::shared_ptr<Display> display;
    /// Bytes of graphics memory to work with, for tests. Not set: what the device has.
    std::optional<uint64_t> graphics_memory;
    /// Bytes of main memory that can still be taken before the system ends the program. Set only where a system does that and the graphics chip
    /// uses the same memory. Then loaded photos give way to each other, a photo that is still too large is shown without its detail work, and
    /// an export fails instead. It comes from the render thread.
    std::function<uint64_t()> spare_memory;
    /// Gets what was unusual about a photo, from the render thread.
    std::function<void(const std::string &)> log;
};

/// Uses the device of the window or the best one of the computer. The graphics context is created with the first request.
///
/// Completions come from the render thread, so they must be short, throw nothing and not destroy the renderer. They
/// can send new requests.
///
/// The image is upright. RenderRequest::region is a part of the upright image.
class GpuRenderer : public model::Renderer
{
public:
    explicit GpuRenderer(std::shared_ptr<model::PhotoSource> source, RendererOptions options = {});
    /// Completes waiting requests with Cancelled. Waits until files that are being read have ended.
    ~GpuRenderer() override;

    void render(model::RenderRequest request, RenderDone done) override;
    void probe(const model::PhotoId & photo, model::Point sensor_point, float radius, ProbeDone done) override;
    void chooseSources(const model::PhotoId & photo, model::Spots spots, std::vector<size_t> chosen, model::Priority priority,
        SpotsDone done) override;
    void forget(const model::PhotoId & photo) override;
    void releasePhotos() override;
    void releaseKeptDetail() override;
    void releaseOtherPhotos() override;
    void pause(bool is_paused) override;
    void compare(const model::PhotoId & photo, std::shared_ptr<const model::EditState> edited,
        std::shared_ptr<const model::EditState> before) override;
    bool hasLittleMemory() const override;
private:
    std::unique_ptr<Scheduler> m_scheduler;
};
}
