#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>
#include <Eigen/Dense>
#include <color/color_temperature.h>
#include <color/output_space.h>
#include <color/profile.h>
#include "model/edit.h"
#include "model/error.h"
#include "model/image.h"
#include "model/photo.h"

namespace model
{
enum class Priority
{
    VisiblePreview,
    VisibleThumbnail,
    Export,
    Analysis
};

enum class ViewId : uint64_t
{
};

/// A picture that stays in the memory of the graphics chip. Only the window that shows it knows the real type.
class DisplayImage
{
public:
    virtual ~DisplayImage() = default;
};

struct RenderRequest
{
    PhotoId photo;
    std::shared_ptr<const EditState> state;
    std::shared_ptr<const color::CameraProfile> profile;
    color::ColorTemperature white_balance; /// used instead of the one in the state, which can be as shot
    Rect region;
    Size output_size;
    OutputFormat format = OutputFormat::Rgba8;
    color::OutputSpace colours = color::OutputSpace::Srgb; /// others only without statistics and not for_window
    Priority priority = Priority::VisiblePreview;
    std::optional<ViewId> view; /// a new request replaces a waiting one with the same view
    bool may_be_unfinished = false; /// the photo can come without its detail work, when that is not ready
    bool for_window = false; /// the result can be a DisplayImage instead of pixels
};

struct RenderStatistics
{
    std::array<std::array<uint32_t, 256>, 3> histogram{}; /// red, green, blue
    float clipped_share = 0.0f; /// 0 to 1 of the pixels
};

struct RenderResult
{
    Image image; /// without pixels when there is a display_image
    std::optional<RenderStatistics> statistics; /// only for visible previews and requests for_window
    std::shared_ptr<DisplayImage> display_image;
    bool finished = true; /// false: a later request gives a better picture, see RenderRequest::may_be_unfinished
    bool detail_skipped = false; /// too little graphics memory for the noise reduction and the sharpening it should have
    std::optional<LensDataSource> fringes_corrected; /// from which data. Empty when the photo is shown with its fringes
};

/// Calls return at once. The completion runs exactly once, on any thread.
class Renderer
{
public:
    using RenderDone = std::function<void(Result<RenderResult>)>;
    using ProbeDone = std::function<void(Result<Eigen::Vector3f>)>;

    using SpotsDone = std::function<void(Result<Spots>)>;

    virtual ~Renderer() = default;

    virtual void render(RenderRequest request, RenderDone done) = 0;
    /// Average camera colour. The point is on the active area of the sensor, the radius is a share of its width.
    virtual void probe(const PhotoId & photo, Point sensor_point, float radius, ProbeDone done) = 0;
    /// Finds the areas that repair the spots with these indices best. The answer has all spots. It depends only on the photo and
    /// the places and sizes of the spots.
    virtual void chooseSources(const PhotoId &, Spots, std::vector<size_t>, Priority, SpotsDone done)
    {
        done(std::unexpected(Error{ErrorCode::Unsupported, "this program cannot repair spots"}));
    }
    /// The file with this path was moved or removed. Later requests read what is there then.
    virtual void forget(const PhotoId &) {}
    /// Gives back the graphics memory of all photos that no request needs, also of the visible one. Later requests load them again.
    virtual void releasePhotos() {}
    /// Gives back what only saves time: noise reductions kept for the sharpening and for the other side of a comparison.
    virtual void releaseKeptDetail() {}
    /// Gives back the photos that no request needs, except the visible one.
    virtual void releaseOtherPhotos() {}
    /// While nobody sees the window, only exports go on. The other requests wait, and their photos leave the graphics memory.
    virtual void pause(bool) {}
    /// The window shows the photo with both states side by side, so the noise reduction and the sharpening of both stay ready
    /// when there is enough graphics memory. Null for the second state ends it.
    virtual void compare(const PhotoId &, std::shared_ptr<const EditState>, std::shared_ptr<const EditState>) {}
    /// The graphics memory is small or a part of the main memory. True until the renderer knows it, after its first work.
    virtual bool hasLittleMemory() const { return true; }
};
}
