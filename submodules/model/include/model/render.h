#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <Eigen/Dense>
#include <color/color_temperature.h>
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

struct RenderRequest
{
    PhotoId photo;
    std::shared_ptr<const EditState> state;
    std::shared_ptr<const color::CameraProfile> profile;
    color::ColorTemperature white_balance; /// used instead of the one in the state, which can be as shot
    Rect region;
    Size output_size;
    OutputFormat format = OutputFormat::Rgba8;
    Priority priority = Priority::VisiblePreview;
    std::optional<ViewId> view; /// a new request replaces a waiting one with the same view
};

struct RenderStatistics
{
    std::array<std::array<uint32_t, 256>, 3> histogram{}; /// red, green, blue
    float clipped_share = 0.0f; /// 0 to 1 of the pixels
};

struct RenderResult
{
    Image image;
    std::optional<RenderStatistics> statistics; /// only for previews
};

/// Calls return at once. The completion runs exactly once, on any thread.
class Renderer
{
public:
    using RenderDone = std::function<void(Result<RenderResult>)>;
    using ProbeDone = std::function<void(Result<Eigen::Vector3f>)>;

    virtual ~Renderer() = default;

    virtual void render(RenderRequest request, RenderDone done) = 0;
    /// Average camera colour. The point is on the active area of the sensor, the radius is a share of its width.
    virtual void probe(const PhotoId & photo, Point sensor_point, float radius, ProbeDone done) = 0;
};
}
