#include "checks.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>
#include <color/levels.h>
#include "render_setup.h"

namespace render
{
namespace
{
const int32_t MAX_SIDE = 65535;
const int64_t MAX_PIXELS = int64_t(1) << 28;
const float ROUNDING = 1e-5f; /// of a region that was calculated to end at the border

std::unexpected<model::Error> error(model::ErrorCode code, std::string message)
{
    return std::unexpected(model::Error{code, std::move(message)});
}

std::unexpected<model::Error> invalid(std::string message)
{
    return error(model::ErrorCode::InvalidValue, std::move(message));
}

bool isShare(float value)
{
    return value >= 0.0f && value <= 1.0f;
}

bool isSideOfImage(float start, float length)
{
    return isShare(start) && length > 0.0f && start + length <= 1.0f + ROUNDING;
}

bool hasDifferentX(const color::ToneCurve & curve)
{
    std::vector<float> x;
    for (const Eigen::Vector2f & point : curve.points)
        x.push_back(point.x());
    std::ranges::sort(x);
    return std::ranges::adjacent_find(x) == x.end();
}

bool isUsable(const color::HueSatMap & map)
{
    const auto isDivision = [](uint32_t value) { return value >= 1 && value <= 1024; };
    return isDivision(map.hue_divisions) && isDivision(map.sat_divisions) && isDivision(map.val_divisions) &&
        map.deltas.size() == size_t(map.hue_divisions) * map.sat_divisions * map.val_divisions;
}

bool isUsable(const color::CameraProfile & profile)
{
    return profile.T_ColorMatrices.size() >= 2 && profile.T_CameraCalibrations.size() >= 2 &&
        profile.calibration_temperatures.size() >= 2 && profile.T_ForwardMatrices.size() != 1 &&
        std::ranges::all_of(profile.hue_sat_map, [](const color::HueSatMap & map) { return isUsable(map); }) &&
        (!profile.look_table || isUsable(*profile.look_table)) &&
        (!profile.look || profile.look->curve.size() >= 2);
}
}

model::Result<void> checkRequest(const model::RenderRequest & request)
{
    if (!request.state || !request.profile)
        return invalid("the request has no edit state or no profile");
    if (request.state->process_version != 0)
        return error(model::ErrorCode::Unsupported, "the edit was made for another version of the image calculation");
    if (!isUsable(*request.profile))
        return invalid("the profile is not complete");
    const model::Tone & tone = request.state->tone;
    const model::Colour & colour = request.state->colour;
    const std::array numbers{tone.exposure, tone.contrast, tone.highlights, tone.shadows, tone.whites, tone.blacks,
        colour.vibrance, colour.saturation, request.white_balance.temperature(), request.white_balance.tint()};
    if (!std::ranges::all_of(numbers, [](float value) { return std::isfinite(value); }) || request.white_balance.temperature() <= 0.0f)
        return invalid("a setting is not a usable number");
    if (!std::ranges::all_of(request.state->tone.curve.points,
            [](const Eigen::Vector2f & point) { return isShare(point.x()) && isShare(point.y()); }))
        return invalid("the points of the tone curve must be from 0 to 1");
    if (!hasDifferentX(request.state->tone.curve))
        return invalid("two points of the tone curve have the same x");
    if (!color::isUsable(request.state->framing))
        return invalid("the crop, the angle or the turn is not usable");
    if (const auto spots = checkSpots(request.state->spots); !spots)
        return spots;
    if (const auto adjustments = checkLocalAdjustments(request.state->local_adjustments); !adjustments)
        return adjustments;
    if (!isSideOfImage(request.region.x, request.region.width) || !isSideOfImage(request.region.y, request.region.height))
        return invalid("the region must be inside the image, from 0 to 1, and not empty");
    const auto [width, height] = request.output_size;
    if (width < 1 || height < 1 || width > MAX_SIDE || height > MAX_SIDE || int64_t(width) * height > MAX_PIXELS)
        return invalid("an image of " + std::to_string(width) + " x " + std::to_string(height) + " pixels is not possible");
    if (pixelSize(request.format) == 0)
        return invalid("unknown image format");
    if (request.for_window && request.colours != color::OutputSpace::Srgb)
        return invalid("the window shows only sRGB");
    return {};
}

model::Result<void> checkSpots(const model::Spots & spots)
{
    if (spots.size() > model::Spot::MAX_COUNT)
        return invalid("there are too many spots");
    if (!std::ranges::all_of(spots, [](const model::Spot & spot) {
            return isShare(spot.centre.x) && isShare(spot.centre.y) && isShare(spot.source.x) && isShare(spot.source.y) &&
                spot.radius > 0.0f && spot.radius <= model::Spot::MAX_RADIUS;
        }))
        return invalid("a spot is not usable");
    return {};
}

model::Result<void> checkLocalAdjustments(const model::LocalAdjustments & adjustments)
{
    if (adjustments.size() > model::LocalAdjustment::MAX_COUNT)
        return invalid("there are too many gradients");
    using model::LocalAdjustment;
    const auto isFinite = [](auto... values) { return (std::isfinite(values) && ...); };
    const auto isPosition = [](model::Point point) {
        return point.x >= LocalAdjustment::MIN_POSITION && point.x <= LocalAdjustment::MAX_POSITION &&
            point.y >= LocalAdjustment::MIN_POSITION && point.y <= LocalAdjustment::MAX_POSITION;
    };
    const auto isRadius = [](float radius) { return radius >= LocalAdjustment::MIN_RADIUS && radius <= LocalAdjustment::MAX_RADIUS; };
    for (const model::LocalAdjustment & adjustment : adjustments)
    {
        const model::LocalSettings & settings = adjustment.settings;
        bool is_usable = isFinite(settings.exposure, settings.contrast, settings.highlights, settings.shadows, settings.saturation);
        if (const auto * linear = std::get_if<model::LinearShape>(&adjustment.shape))
            is_usable &= isPosition(linear->start) && isPosition(linear->end) &&
                std::hypot(linear->end.x - linear->start.x, linear->end.y - linear->start.y) >= LocalAdjustment::MIN_LENGTH;
        else
        {
            const auto & radial = std::get<model::RadialShape>(adjustment.shape);
            is_usable &= isPosition(radial.centre) && isRadius(radial.radius_x) && isRadius(radial.radius_y) &&
                std::isfinite(radial.angle) && isShare(radial.feather);
        }
        if (!is_usable)
            return invalid("a gradient is not usable");
    }
    return {};
}

model::Result<void> checkProbe(model::Point point, float radius)
{
    if (!isShare(point.x) || !isShare(point.y) || !isShare(radius))
        return invalid("the point and the radius must be from 0 to 1");
    return {};
}

model::Result<void> checkSensor(const model::SensorInfo & sensor)
{
    const auto [width, height] = sensor.size;
    const color::Rect2i & area = sensor.linearization.active_area;
    if (width < 1 || height < 1 || int64_t(width) * height > MAX_PIXELS ||
        area.x < 0 || area.y < 0 || area.w < 1 || area.h < 1 || area.w > width - area.x || area.h > height - area.y)
        return error(model::ErrorCode::Corrupt, "the size of the sensor is wrong");
    const color::MosaicInfo & mosaic = sensor.mosaic;
    const bool is_xtrans = mosaic.pattern == color::MosaicInfo::PATTERN_XTRANS && std::ranges::max(mosaic.xtrans) <= 2;
    const bool is_linear = mosaic.pattern == color::MosaicInfo::PATTERN_LINEAR && mosaic.data_format == color::SampleType::UInt16;
    if (!is_xtrans && !is_linear && (mosaic.pattern < color::MosaicInfo::PATTERN_RGGB || mosaic.pattern > color::MosaicInfo::PATTERN_BGGR))
        return error(model::ErrorCode::Unsupported, "this colour pattern of the sensor is not supported");
    if (!color::areUsable(sensor.linearization))
        return error(model::ErrorCode::Corrupt, "the black and white levels are wrong");
    return {};
}

size_t sampleBytes(const model::SensorInfo & sensor)
{
    const size_t sample = sensor.mosaic.data_format == color::SampleType::UInt8 ? 1 : 2;
    const size_t colours = sensor.mosaic.pattern == color::MosaicInfo::PATTERN_LINEAR ? 3 : 1;
    return size_t(sensor.size.width) * sensor.size.height * sample * colours;
}
}
