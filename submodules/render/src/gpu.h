#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>
#include <Eigen/Dense>
#include <model/image.h>
#include <model/photo.h>
#include <model/render.h>
#include "render/display.h"
#include "render_setup.h"

namespace render
{
struct PixelRect
{
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = 0;
    int32_t height = 0;

    bool operator==(const PixelRect &) const = default;
};

struct Strip
{
    int32_t first_row = 0;
    int32_t rows = 0;
};

struct StripStatistics
{
    std::array<std::array<uint32_t, 256>, 3> histogram{};
    uint32_t clipped = 0; /// pixels with a channel at its highest value
};

/// A demosaiced photo in graphics memory.
class GpuPhoto
{
public:
    virtual ~GpuPhoto() = default;
};

/// One graphics context. It belongs to one thread, and so do its photos, which must be destroyed before it. A call
/// that fails throws a std::exception. Then the context is given up.
class Gpu
{
public:
    virtual ~Gpu() = default;

    virtual model::Size maxImageSize() const = 0;
    virtual std::unique_ptr<GpuPhoto> load(const model::SensorInfo & sensor, std::span<const std::byte> samples) = 0;
    /// Writes the packed rows of the strip. The statistics can be null.
    virtual void render(const GpuPhoto & photo, const RenderSetup & setup, const Strip & strip,
        std::span<std::byte> pixels, StripStatistics * statistics) = 0;
    /// The strips have to come from top to bottom. The format is Rgba8.
    virtual void render(const GpuPhoto & photo, const RenderSetup & setup, const Strip & strip,
        const WindowImage & target, StripStatistics * statistics) = 0;
    /// Linear camera colours, 0 to 1.
    virtual std::vector<Eigen::Vector3f> read(const GpuPhoto & photo, const PixelRect & area) = 0;
};
}
