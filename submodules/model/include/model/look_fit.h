#pragma once

#include <atomic>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>
#include <color/camera_look.h>
#include "model/error.h"
#include "model/photo.h"

namespace model
{
enum class SkipReason
{
    Unreadable,
    OtherCamera,
    OtherStyle,
    SmallPreview, /// or none
    OtherShape, /// the preview shows another part of the picture
    NoMatch, /// the preview is not the picture of these sensor data
    FewSamples, /// too few smooth and well exposed areas
    SameScene, /// as a photo that is used
    Extreme /// a scene that no look can predict
};

struct SkippedPhoto
{
    PhotoId photo;
    SkipReason reason;
};

/// Colour difference (Delta E 76) between the look and the pictures of the camera.
struct LookError
{
    float mean = 0.0f;
    float percentile_95 = 0.0f;
};

/// The test of a look that was calculated without this scene.
struct LookScene
{
    PhotoId photo;
    LookError error;
    std::optional<LookError> present_error; /// of LookRequest::present_look
};

enum class LookRating
{
    Good,
    Provisional,
    Refused
};

struct LookRequest
{
    static constexpr size_t MAX_PHOTOS = 40;

    std::vector<PhotoId> photos;
    std::vector<std::string> cameras; /// every name of the camera, as in Metadata::model
    std::optional<std::string> picture_style; /// empty for photos in which it is unknown
    std::optional<color::CameraLookData> present_look; /// for comparing
};

struct LookReport
{
    LookRating rating = LookRating::Refused;
    std::string refusal; /// a message, empty unless refused for a reason that the errors do not show
    std::optional<color::CameraLookData> look; /// empty when refused
    LookError error; /// mean of the scenes
    std::optional<LookError> present_error; /// empty without a present look, or when it has a HueSatMap
    std::vector<LookScene> scenes;
    std::vector<SkippedPhoto> skipped;
    std::vector<PhotoId> examples; /// up to three scenes, from a well to a badly predicted one
};

enum class LookStep
{
    ComparePhotos,
    CalculateLook /// and test it
};

struct LookProgress
{
    LookStep step;
    size_t done; /// photos or scenes
    size_t total;
    float share; /// 0 to 1 of the whole work
};

/// Called from any thread, but never twice at the same time.
using LookProgressFunction = std::function<void(const LookProgress &)>;

/// Learns the look of a camera from raw photos and the pictures the camera stored in them.
class LookFitter
{
public:
    virtual ~LookFitter() = default;

    /// Blocks, so it belongs on a worker. Fails only when it is stopped or the request is wrong. Too few or too bad
    /// photos give a refused report.
    virtual Result<LookReport> fit(const LookRequest & request, const std::atomic<bool> & stop,
        const LookProgressFunction & progress) = 0;
};
}
