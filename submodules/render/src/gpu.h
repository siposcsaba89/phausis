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
#include "detail_settings.h"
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
    virtual bool hasLittleMemory() const = 0;
    /// The photo has no detail work yet, but its clipped highlights can already be rebuilt.
    virtual std::unique_ptr<GpuPhoto> load(const model::PhotoInfo & info, std::span<const std::byte> samples, bool with_highlights) = 0;
    /// Whether render() can show the photo with rebuilt highlights or without them, as asked. improveDetail() changes it.
    virtual bool hasHighlights(const GpuPhoto & photo, bool rebuilt) const = 0;
    /// Whether render() can show the photo with these settings.
    virtual bool hasDetail(const GpuPhoto & photo, const DetailSettings & settings) const = 0;
    /// Before render(), because a photo can have two results: takes the one that suits the settings best. When none has them,
    /// it avoids the one that belongs to the other side of a comparison. This costs no time.
    virtual void chooseDetail(GpuPhoto & photo, const DetailSettings & settings, const DetailSettings * other) = 0;
    virtual bool hasTwoDetails(const GpuPhoto & photo) const = 0;
    /// Leaves only the result that was chosen last.
    virtual void dropOtherDetail(GpuPhoto & photo) = 0;
    /// One step towards it, to be repeated until hasDetail(). Until then render() shows what it showed before. A step
    /// for another photo or with other settings gives up what was not finished. Returns false when there is too little
    /// graphics memory for it. Settings that are off always work. A result with the other settings stays when there is
    /// enough memory for both. They can be null.
    virtual bool improveDetail(GpuPhoto & photo, const DetailSettings & settings, const DetailSettings * other) = 0;
    /// Whether the noise reduction with these settings is kept, so that improveDetail() only sharpens and is done after one
    /// short step.
    virtual bool canSharpen(const GpuPhoto & photo, const DetailSettings & settings) const = 0;
    /// Graphics memory for that.
    virtual size_t keptBytes(const GpuPhoto & photo) const = 0;
    /// Memory that improveDetail() is about to reserve with these arguments. 0 while its work goes on.
    virtual uint64_t bytesForDetail(const GpuPhoto & photo, const DetailSettings & settings, const DetailSettings * other) const = 0;
    /// Gives back a noise reduction that is kept and the other result of a comparison, and reserves none for this photo again.
    virtual void dropKeptDetail(GpuPhoto & photo) = 0;
    /// Gives back what does not belong to a photo. Detail work that is not finished starts again.
    virtual void dropBuffers() = 0;
    /// Writes the packed rows of the strip. The statistics can be null.
    virtual void render(const GpuPhoto & photo, const RenderSetup & setup, const Strip & strip,
        std::span<std::byte> pixels, StripStatistics * statistics) = 0;
    /// The strips have to come from top to bottom. The format is Rgba8.
    virtual void render(const GpuPhoto & photo, const RenderSetup & setup, const Strip & strip,
        const WindowImage & target, StripStatistics * statistics) = 0;
    /// Linear camera colours, 0 to 1, without repaired spots.
    virtual std::vector<Eigen::Vector3f> read(const GpuPhoto & photo, const PixelRect & area) = 0;
    /// Samples of the sensor, from black at 0 to white at 1. Clipped ones can be above 1.
    virtual std::vector<float> readSensor(const GpuPhoto & photo, const PixelRect & area) = 0;
};
}
