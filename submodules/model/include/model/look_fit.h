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
    Extreme, /// a scene that no look can predict
    ConvertedFile, /// a DNG, its pictures may be from another program
    Monochrome,
    CreativeFilter,
    UnknownColours, /// the file does not tell the colour space of its pictures
    OtherSensor /// its colour filters are not in cells of 2 x 2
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
    static constexpr size_t MIN_SCENES = 3;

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

struct LookSurveyRequest
{
    std::vector<PhotoId> photos; /// any number
    std::vector<std::vector<std::string>> same_cameras; /// names under which one camera is sold
};

/// A photo of this kind would make the look better.
enum class LookGap
{
    BrightOutdoor,
    OtherLight, /// such as lamps, when all photos were taken in daylight
    BlueSky,
    GreenPlants,
    RedOrOrange,
    Skin,
    BrightAreas,
    DarkAreas
};

/// Photos of one camera in one picture style.
struct LookGroup
{
    std::vector<std::string> cameras; /// this and the next one as in LookRequest
    std::optional<std::string> picture_style;
    size_t photo_count = 0;
    std::vector<PhotoId> chosen; /// for LookRequest::photos, each of another scene
    bool may_have_tone_options = false; /// in some chosen photos the camera may have changed the tones by itself
    std::vector<LookGap> missing; /// in the chosen photos
};

struct LookSurvey
{
    std::vector<LookGroup> groups; /// the largest first
    std::optional<size_t> suggested; /// place in the groups, empty when none has three scenes
    std::vector<SkippedPhoto> skipped; /// these are in no group
};

enum class LookStep
{
    ComparePhotos,
    CalculateLook, /// and test it
    SurveyPhotos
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

    /// Reads only metadata and thumbnails. Blocks, so it belongs on a worker. Fails only when it is stopped.
    virtual Result<LookSurvey> survey(const LookSurveyRequest & request, const std::atomic<bool> & stop,
        const LookProgressFunction & progress) = 0;
    /// Blocks, so it belongs on a worker. Fails only when it is stopped or the request is wrong. Too few or too bad
    /// photos give a refused report.
    virtual Result<LookReport> fit(const LookRequest & request, const std::atomic<bool> & stop,
        const LookProgressFunction & progress) = 0;
};
}
