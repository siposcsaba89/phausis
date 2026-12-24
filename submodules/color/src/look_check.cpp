#include "color/look_check.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>
#include <span>
#include "color/srgb.h"
#include "interpolate.h"

namespace color
{
namespace
{
using Check = std::expected<void, std::string>;

const size_t MAX_CURVE_POINTS = 4096;
const float MAX_BLACK = 0.05f;
const float MIN_WHITE = 0.9f;
const float MAX_NEUTRAL_CHROMA = 0.5f;
const float MAX_SKIN_HUE_SHIFT = 30.0f;
/// Matrix and colour stage of a good look can turn blue and green far in opposite directions, and only their sum counts.
const float MAX_HUE_SHIFT = 60.0f;
const float MIN_CHROMA_RATIO = 0.5f;
const float MAX_CHROMA_RATIO = 3.0f;

const int SKIN_COLOURS = 6;
/// The skin tones, then common colours of nature and paint, as sRGB codes.
const Eigen::Vector3f TEST_COLOURS[]{
    {115, 82, 68}, {194, 150, 130}, {230, 195, 175}, {160, 115, 90}, {90, 60, 48}, {210, 160, 130},
    {98, 122, 157}, {87, 108, 67}, {133, 128, 177}, {103, 189, 170}, {214, 126, 44}, {80, 91, 166},
    {193, 90, 99}, {94, 60, 108}, {157, 188, 64}, {224, 163, 46}, {56, 61, 150}, {70, 148, 73},
    {175, 54, 60}, {231, 199, 31}, {187, 86, 149}, {8, 133, 161}, {135, 175, 215}, {60, 85, 45}};

/// False for a value that is not a number too.
bool isWithin(float value, float low, float high)
{
    return value >= low && value <= high;
}

bool areWithin(std::span<const float> values, float low, float high)
{
    return std::ranges::all_of(values, [=](float v) { return isWithin(v, low, high); });
}

Check checkMatrix(const Eigen::Matrix3f & m)
{
    for (int row = 0; row < 3; ++row)
    {
        if (!isWithin(m.row(row).sum(), 0.99f, 1.01f))
            return std::unexpected("the matrix changes white");
        for (int column = 0; column < 3; ++column)
            if (!(row == column ? isWithin(m(row, column), 0.8f, 2.5f) : isWithin(m(row, column), -1.6f, 0.6f)))
                return std::unexpected("a matrix value is out of range");
    }
    if (!isWithin(m.determinant(), 0.5f, 6.0f))
        return std::unexpected("the matrix is out of range");
    return {};
}

Check checkCurve(const std::vector<float> & x, const std::vector<float> & y)
{
    if (x.empty() || x.size() != y.size() || x.size() > MAX_CURVE_POINTS)
        return std::unexpected("the tone curve has a wrong number of values");
    if (!areWithin(x, 0.0f, 1.0f) || !areWithin(y, 0.0f, 1.0f))
        return std::unexpected("the tone curve is out of range");
    if (!std::ranges::is_sorted(x, std::less_equal<float>()) || !std::ranges::is_sorted(y))
        return std::unexpected("the tone curve must rise");
    if (interpolate(x, y, 0.0f) > MAX_BLACK || interpolate(x, y, 1.0f) < MIN_WHITE)
        return std::unexpected("the tone curve does not go from black to white");
    return {};
}

Check checkStage(const CameraLookData::ColourStage & stage)
{
    const auto & weights = stage.luma_weights;
    if (!areWithin(weights, 0.0f, 1.0f) || weights[1] < 0.1f || !isWithin(weights[0] + weights[1] + weights[2], 0.99f, 1.01f))
        return std::unexpected("bad luma weights");
    const auto & k = stage.chroma_matrix;
    if (!areWithin(k, -5.0f, 5.0f) || !(k[0] * k[3] - k[1] * k[2] > 0.3f))
        return std::unexpected("the chroma matrix is out of range");
    if (!areWithin(stage.saturation_luma, 0.0f, 1.0f) ||
        !std::ranges::is_sorted(stage.saturation_luma, std::less_equal<float>()))
        return std::unexpected("knots must increase");
    if (!areWithin(stage.saturation_gain, 0.1f, 3.0f))
        return std::unexpected("the saturation is out of range");
    return {};
}

Check checkMap(const HueSatMap & map)
{
    for (const HueSatMap::HSBModify & delta : map.deltas)
        if (!isWithin(delta.hue_shift, -60.0f, 60.0f) || !isWithin(delta.sat_scale, 0.2f, 5.0f) ||
            !isWithin(delta.val_scale, 0.2f, 5.0f))
            return std::unexpected("the hue/sat map is out of range");
    return {};
}

Eigen::Vector3f labOf(const Eigen::Vector3f & display)
{
    return labFromLinearSrgb(display.unaryExpr(&srgbDecode));
}

Check checkNeutrals(const CameraLookData & look)
{
    for (int i = 0; i <= 64; ++i)
    {
        const float level = float(i * i) / (64.0f * 64.0f);
        if (!(labOf(displayColour(look, Eigen::Vector3f::Constant(level))).tail<2>().norm() <= MAX_NEUTRAL_CHROMA))
            return std::unexpected("grey does not stay grey");
    }
    return {};
}

/// The brightness at which the look shows the colour as bright as it is.
Eigen::Vector3f sameLightness(const CameraLookData & look, const Eigen::Vector3f & camera, float lightness)
{
    float low = 1e-4f, high = 2.0f;
    for (int i = 0; i < 24; ++i)
    {
        const float middle = std::sqrt(low * high);
        (labOf(displayColour(look, camera * middle)).x() < lightness ? low : high) = middle;
    }
    return labOf(displayColour(look, camera * high));
}

Check checkColours(const CameraLookData & look)
{
    const Eigen::Matrix3f to_camera = look.camera_to_srgb.inverse();
    for (int i = 0; i < int(std::size(TEST_COLOURS)); ++i)
    {
        const float max_shift = i < SKIN_COLOURS ? MAX_SKIN_HUE_SHIFT : MAX_HUE_SHIFT;
        const Eigen::Vector3f linear = (TEST_COLOURS[i] / 255.0f).unaryExpr(&srgbDecode);
        const Eigen::Vector3f plain = labFromLinearSrgb(linear);
        const Eigen::Vector3f shown = sameLightness(look, to_camera * linear, plain.x());
        const float chroma = plain.tail<2>().norm(), shown_chroma = shown.tail<2>().norm();
        const float cosine = plain.tail<2>().dot(shown.tail<2>()) / std::max(chroma * shown_chroma, 1e-6f);
        if (!isWithin(shown_chroma / chroma, MIN_CHROMA_RATIO, MAX_CHROMA_RATIO) ||
            !(cosine >= std::cos(max_shift * std::numbers::pi_v<float> / 180.0f)))
            return std::unexpected("skin or other common colours change too much");
    }
    return {};
}
}

Eigen::Vector3f displayColour(const CameraLookData & look, const Eigen::Vector3f & camera)
{
    Eigen::Vector3f display = look.camera_to_srgb * camera;
    for (float & value : display)
        value = interpolate(look.curve_x, look.curve_y, value);
    if (!look.colour_stage)
        return display;
    const CameraLookData::ColourStage & stage = *look.colour_stage;
    const auto & weights = stage.luma_weights;
    const auto & k = stage.chroma_matrix;
    const float luma = weights[0] * display[0] + weights[1] * display[1] + weights[2] * display[2];
    const float gain = interpolate(stage.saturation_luma, stage.saturation_gain, luma);
    const float cb = display[2] - luma, cr = display[0] - luma;
    const float blue = luma + gain * (k[0] * cb + k[1] * cr);
    const float red = luma + gain * (k[2] * cb + k[3] * cr);
    return {red, (luma - weights[0] * red - weights[2] * blue) / weights[1], blue};
}

Check checkLook(const CameraLookData & look)
{
    return checkMatrix(look.camera_to_srgb)
        .and_then([&] { return checkCurve(look.curve_x, look.curve_y); })
        .and_then([&] { return look.colour_stage ? checkStage(*look.colour_stage) : Check(); })
        .and_then([&] { return look.hue_sat_map ? checkMap(*look.hue_sat_map) : Check(); })
        .and_then([&] { return checkNeutrals(look); })
        .and_then([&] { return checkColours(look); });
}
}
