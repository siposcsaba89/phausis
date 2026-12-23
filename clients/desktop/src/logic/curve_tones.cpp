#include "logic/curve_tones.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <utility>

namespace desktop
{
namespace
{
using Background = std::pair<std::string_view, CurveBackground>;

constexpr Background BACKGROUNDS[] = {
    {"off", CurveBackground::Off},
    {"before", CurveBackground::Before},
    {"before_after", CurveBackground::BeforeAndAfter},
};

std::array<float, 256> calculateLinearLight()
{
    std::array<float, 256> table;
    for (size_t i = 0; i < table.size(); ++i)
    {
        const float value = float(i) / 255.0f;
        table[i] = value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
    }
    return table;
}

const std::array<float, 256> & linearLight()
{
    static const std::array<float, 256> table = calculateLinearLight();
    return table;
}

size_t binOf(float value)
{
    return size_t(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
}
}

std::string_view nameOf(CurveBackground background)
{
    return std::ranges::find(BACKGROUNDS, background, &Background::second)->first;
}

std::optional<CurveBackground> findCurveBackground(std::string_view name)
{
    const auto found = std::ranges::find(BACKGROUNDS, name, &Background::first);
    return found == std::end(BACKGROUNDS) ? std::nullopt : std::optional(found->second);
}

bool showsBefore(CurveBackground background)
{
    return background != CurveBackground::Off;
}

bool showsAfter(CurveBackground background)
{
    return background == CurveBackground::BeforeAndAfter;
}

std::shared_ptr<const model::EditState> withoutCurve(const model::EditState & state)
{
    auto result = std::make_shared<model::EditState>(state);
    result->tone.curve.points = {{0.0f, 0.0f}, {1.0f, 1.0f}};
    return result;
}

model::RenderStatistics countCurveInputs(const model::Image & picture, const color::CameraProfile & profile,
    const color::ColorTemperature & white_balance)
{
    model::RenderStatistics result;
    if (picture.format != model::OutputFormat::Rgb8)
        return result;
    if (profile.look)
    {
        for (size_t i = 0; i + 2 < picture.pixels.size(); i += 3)
            for (size_t channel = 0; channel < 3; ++channel)
                ++result.histogram[channel][size_t(picture.pixels[i + channel])];
        return result;
    }
    const std::array<float, 256> & linear = linearLight();
    color::UserCameraProfile user;
    user.color_params.color_temprature = white_balance;
    user.updateCameraProfile(profile);
    const Eigen::Matrix3f to_input = user.T_Final_RGB.inverse();
    for (size_t i = 0; i + 2 < picture.pixels.size(); i += 3)
    {
        const Eigen::Vector3f input = to_input * Eigen::Vector3f(linear[size_t(picture.pixels[i])],
            linear[size_t(picture.pixels[i + 1])], linear[size_t(picture.pixels[i + 2])]);
        for (int channel = 0; channel < 3; ++channel)
            ++result.histogram[size_t(channel)][binOf(input[channel])];
    }
    return result;
}

model::RenderStatistics onCurveScale(const model::RenderStatistics & finished, bool has_look)
{
    if (has_look)
        return finished;
    model::RenderStatistics result;
    for (size_t channel = 0; channel < finished.histogram.size(); ++channel)
        for (size_t bin = 0; bin < finished.histogram[channel].size(); ++bin)
            result.histogram[channel][binOf(linearLight()[bin])] += finished.histogram[channel][bin];
    return result;
}
}
