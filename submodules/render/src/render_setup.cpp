#include "render_setup.h"

#include <algorithm>
#include <cmath>

#include <CVLight/light_base.h>
#include <color/curve.h>
#include <color/profile.h>
#include <model/geometry.h>
#include <model/tone.h>

namespace render
{
namespace
{
constexpr int USER_CURVE_SIZE = 1025;
constexpr float PURPLE_STEP = 2.0f; /// in pixels of the photo, the light reaches about 3 times as far
constexpr float MAX_HEADROOM = 8.0f;
constexpr float MAX_WHITES_GAIN = 8.0f; /// for blown areas that the exposure has darkened
constexpr float SMALLEST_MULTIPLIER = 0.125f; /// smaller ones would lose too much in 16 bits

Matrix toRows(const Eigen::Matrix3f & matrix)
{
    Matrix rows;
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            rows[size_t(row) * 3 + column] = matrix(row, column);
    return rows;
}

HueSatTable toTable(const color::HueSatMap & map)
{
    HueSatTable table{int32_t(map.sat_divisions), int32_t(map.hue_divisions), int32_t(map.val_divisions)};
    table.deltas.reserve(map.deltas.size() * 4);
    for (const color::HueSatMap::HSBModify & delta : map.deltas)
        table.deltas.insert(table.deltas.end(), {delta.hue_shift, delta.sat_scale, delta.val_scale, 0.0f});
    return table;
}

Matrix outputToSensor(const model::RenderRequest & request, const color::Geometry & geometry)
{
    const Eigen::Vector2d image = geometry.imageSize().cast<double>();
    const model::Rect & region = request.region;
    const Eigen::Affine2d output_to_image = Eigen::Translation2d(region.x * image.x(), region.y * image.y()) *
        Eigen::Scaling(region.width * image.x() / request.output_size.width, region.height * image.y() / request.output_size.height);
    return toRows((geometry.imagePixelsToSensor() * output_to_image).matrix().cast<float>());
}

/// An output pixel covers less than 3 pixels of the chosen image in each direction. Starting at 1.5 instead of 1 keeps
/// details equally sharp everywhere when the scale is not a power of two.
int32_t halvingsFor(const Matrix & output_to_sensor)
{
    const auto & m = output_to_sensor;
    const float covered = std::max(std::hypot(m[0], m[3]), std::hypot(m[1], m[4]));
    return covered < 3.0f ? 0 : int32_t(std::log2(covered / 1.5f));
}

std::vector<float> standardCurve()
{
    const float * start = color::getDefaultToneTableData();
    return {start, start + color::getDefaultToneTableSize() / sizeof(float)};
}

std::vector<float> straightCurve()
{
    std::vector<float> values(USER_CURVE_SIZE);
    for (size_t i = 0; i < values.size(); ++i)
        values[i] = float(i) / float(values.size() - 1);
    return values;
}

std::vector<float> userCurve(const color::ToneCurve & curve, bool is_needed)
{
    const std::vector<float> straight = straightCurve();
    std::vector<float> values = straight;
    if (!curve.points.empty())
    {
        color::TableF table;
        color::calculateLookUpTable(curve.points, table, color::LUT_CURVE_TYPE_SPLINE, USER_CURVE_SIZE);
        values = std::move(table.table_data);
    }
    const auto same = [](float a, float b) { return std::abs(a - b) < 1e-6f; };
    if (!is_needed && std::ranges::equal(values, straight, same))
        return {};
    return values;
}

/// How far rebuilt highlights can reach above white. Not from the white balance of the edit, which must not change the brightness.
float roomAsShot(const model::PhotoInfo & photo)
{
    return photo.sensor.mosaic.pattern == color::MosaicInfo::PATTERN_LINEAR ? 1.0f : 1.0f / std::ranges::min(demosaicMultipliers(photo));
}

std::optional<LightSetup> lightOf(const model::EditState & state)
{
    const auto share = [](float value) { return std::clamp(value / 100.0f, -1.0f, 1.0f); };
    const model::Tone & tone = state.tone;
    const LightSetup light{share(tone.contrast), share(tone.highlights), share(tone.shadows), share(tone.whites),
        share(state.colour.vibrance), share(state.colour.saturation), std::exp2(tone.exposure)};
    const bool is_used = light.usesBase() || light.contrast != 0.0f || light.whites != 0.0f || light.vibrance != 0.0f ||
        light.saturation != 0.0f;
    return is_used ? std::optional(light) : std::nullopt;
}
}

RenderSetup prepareRender(const model::RenderRequest & request, const model::PhotoInfo & photo)
{
    const color::CameraProfile & profile = *request.profile;
    color::UserCameraProfile user;
    user.color_params.color_temprature = request.white_balance;
    user.color_params.exposure = request.state->tone.exposure;
    user.color_params.shadows = model::blackPointOf(request.state->tone.blacks);
    user.color_params.gain = photo.gain;
    user.color_params.shadow_scale = photo.shadow_scale;
    user.updateCameraProfile(profile);

    RenderSetup setup;
    setup.output_size = request.output_size;
    setup.format = request.format;
    setup.spots = request.state->spots;

    const color::Geometry geometry = model::geometryOf(photo, *request.state);
    setup.output_to_sensor = outputToSensor(request, geometry);
    setup.distortion = geometry.distortion;
    setup.halvings = halvingsFor(setup.output_to_sensor);
    if (request.state->lens.fringes)
        setup.fringes = photo.lens.fringes;
    if (request.state->lens.vignetting)
        setup.vignetting = photo.lens.vignetting;
    setup.gains = photo.gains;
    setup.gain_table = photo.gain_table;
    setup.camera_to_pro_photo = toRows(user.T_RGB_Cam);
    setup.camera_white = {user.camera_white.x(), user.camera_white.y(), user.camera_white.z()};
    setup.keeps_hue = request.state->detail.highlights && photo.sensor.mosaic.pattern != color::MosaicInfo::PATTERN_LINEAR;
    setup.removes_purple = setup.keeps_hue && request.state->lens.fringes;
    if (!profile.hue_sat_map.empty())
        setup.hue_sat_map = toTable(user.hue_sat_map_I);
    setup.blown = std::exp2(user.exposure(roomAsShot(photo)));
    setup.black = user.black();
    if (profile.look_table)
        setup.look_table = toTable(*profile.look_table);

    setup.light = lightOf(*request.state);
    if (profile.look)
    {
        setup.look_curve = profile.look->curve;
        setup.look_stage.assign(profile.look->stage.begin(), profile.look->stage.end());
    }
    else
        setup.tone_curve = profile.is_natural ? straightCurve() : standardCurve();
    setup.user_curve = userCurve(request.state->tone.curve, profile.look || setup.light);
    setup.pro_photo_to_output = toRows(user.T_Final_RGB);
    if (request.colours != color::OutputSpace::Srgb)
    {
        const Matrix from_srgb = toRows(color::fromLinearSrgb(request.colours).cast<float>());
        setup.output_space.assign(from_srgb.begin(), from_srgb.end());
        const double power = color::powerOf(request.colours);
        setup.output_space.push_back(power == 0.0 ? 0.0f : float(1.0 / power));
    }
    return setup;
}

namespace
{
std::array<float, 3> storedWhite(const RenderSetup & setup, const std::array<float, 3> & photo_scales)
{
    std::array<float, 3> white = setup.camera_white;
    for (size_t i = 0; i < white.size(); ++i)
        white[i] *= photo_scales[i];
    return white;
}
}

float photoHeadroom(const RenderSetup & setup, const std::array<float, 3> & photo_scales)
{
    return setup.keeps_hue ? std::max(1.0f / std::ranges::max(storedWhite(setup, photo_scales)), 1.0f) : 1.0f;
}

WhiteSetup whiteSetup(const RenderSetup & setup, const std::array<float, 3> & photo_scales, float stored_black)
{
    const std::array<float, 3> white = storedWhite(setup, photo_scales);
    const float room = photoHeadroom(setup, photo_scales);
    const float darker = std::clamp(1.0f / setup.blown, 1.0f, room);
    const float recovered = setup.light ? std::max(-setup.light->highlights, 0.0f) : 0.0f;

    WhiteSetup result;
    if (recovered > 0.0f)
        result.headroom = std::pow(std::clamp((setup.blown * room - setup.black) / (1.0f - setup.black), 1.0f, MAX_HEADROOM), recovered);
    const float limit = result.limit = darker * std::pow(room / darker, recovered);
    result.exposure = setup.blown * limit;
    const float brightest = std::min((result.headroom * (1.0f - setup.black) + setup.black) / result.exposure, 1.0f);
    for (size_t i = 0; i < white.size(); ++i)
    {
        result.camera_white[i] = white[i] * limit;
        result.camera_white[4 + i] = result.camera_white[i] * (setup.keeps_hue ? brightest : 1.0f);
        for (size_t row = 0; row < 3; ++row)
            result.camera_to_pro_photo[row * 3 + i] = setup.camera_to_pro_photo[row * 3 + i] / (photo_scales[i] * limit);
    }
    const float whitened = std::clamp(-std::log2(setup.blown), 0.0f, 1.0f);
    result.camera_white[3] = result.camera_white[7] = setup.keeps_hue ? 1.0f : -whitened;
    result.camera_white[8] = setup.removes_purple ? std::ldexp(PURPLE_STEP, -setup.halvings) : 0.0f;
    result.camera_white[9] = white[1];
    result.camera_white[10] = stored_black;
    return result;
}

std::vector<float> lightNumbers(const RenderSetup & setup, float headroom)
{
    if (!setup.light)
        return {};
    const LightSetup & light = *setup.light;
    const float blown = std::clamp((setup.blown - setup.black) / (1.0f - setup.black), 1.0f / MAX_WHITES_GAIN, 1.0f);
    return {light.shadows * (light.shadows > 0.0f ? 1.2f : 0.7f), light.highlights * (light.highlights > 0.0f ? 1.2f : 1.86f),
        std::exp2(0.7f * light.contrast), light.whites * (light.whites > 0.0f ? 0.2f : 0.3f), light.saturation,
        light.vibrance, std::cbrt(headroom), std::cbrt(blown)};
}

std::array<float, 3> baseScales(const std::array<float, 3> & multipliers, const std::array<float, 3> & photo_scales)
{
    const float white = std::ranges::min(multipliers);
    std::array<float, 3> scales;
    for (size_t i = 0; i < scales.size(); ++i)
        scales[i] = multipliers[i] / (photo_scales[i] * white);
    return scales;
}

std::vector<float> baseNumbers(const RenderSetup & setup, const napalm::ImgRegion & photo, float limit,
    const std::array<float, 3> & multipliers, const std::array<float, 3> & photo_scales)
{
    const std::array<float, 3> scales = baseScales(multipliers, photo_scales);
    const Eigen::Vector3f white = Eigen::Vector3f(1.0f / multipliers[0], 1.0f / multipliers[1], 1.0f / multipliers[2]) *
        std::ranges::min(multipliers);
    const Eigen::Vector3f colour =
        Eigen::Map<const Eigen::Matrix<float, 3, 3, Eigen::RowMajor>>(setup.camera_to_pro_photo.data()) * white;
    const float brightness = 0.5f * colour.dot(Eigen::Vector3f(0.2880f, 0.7119f, 0.0001f)) + 0.5f * colour.maxCoeff();
    std::vector<float> numbers{1.0f, std::ldexp(1.0f, setup.halvings) / float(cvl::LightBase::cellSize(photo))};
    for (size_t i = 0; i < scales.size(); ++i)
        numbers.push_back(cvl::LightBase::WEIGHTS[i] * scales[i]);
    numbers.push_back(brightness / limit);
    return numbers;
}

std::array<float, 3> demosaicMultipliers(const model::PhotoInfo & photo)
{
    const auto usable = [](const Eigen::Vector3f & white) { return white.allFinite() && white.minCoeff() > 0.0f; };
    Eigen::Vector3f white = photo.as_shot_neutral.value_or(Eigen::Vector3f::Zero());
    if (!usable(white) && !photo.own_profiles.empty())
    {
        color::UserCameraProfile daylight;
        daylight.updateCameraProfile(photo.own_profiles.front());
        white = daylight.camera_white;
    }
    if (!usable(white))
        return {1.0f, 1.0f, 1.0f};
    const Eigen::Vector3f multipliers = (white.minCoeff() / white.array()).max(SMALLEST_MULTIPLIER);
    return {multipliers.x(), multipliers.y(), multipliers.z()};
}

size_t pixelSize(model::OutputFormat format)
{
    switch (format)
    {
    case model::OutputFormat::Rgb8: return 3;
    case model::OutputFormat::Rgba8: return 4;
    case model::OutputFormat::Rgb16: return 6;
    }
    return 0;
}
}
