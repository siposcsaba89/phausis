#include "logic/curve_tones.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace desktop
{
namespace
{
std::array<float, 256> linearLight()
{
    std::array<float, 256> table;
    for (size_t i = 0; i < table.size(); ++i)
    {
        const float value = float(i) / 255.0f;
        table[i] = value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
    }
    return table;
}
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
    static const std::array<float, 256> LINEAR = linearLight();
    color::UserCameraProfile user;
    user.color_params.color_temprature = white_balance;
    user.updateCameraProfile(profile);
    const Eigen::Matrix3f to_input = user.T_Final_RGB.inverse();
    for (size_t i = 0; i + 2 < picture.pixels.size(); i += 3)
    {
        const Eigen::Vector3f input = to_input * Eigen::Vector3f(LINEAR[size_t(picture.pixels[i])],
            LINEAR[size_t(picture.pixels[i + 1])], LINEAR[size_t(picture.pixels[i + 2])]);
        for (int channel = 0; channel < 3; ++channel)
            ++result.histogram[size_t(channel)][size_t(std::lround(std::clamp(input[channel], 0.0f, 1.0f) * 255.0f))];
    }
    return result;
}
}
