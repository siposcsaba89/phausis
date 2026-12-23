#include "color/camera_look.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include "color/conversion.h"

namespace color
{
namespace
{
const int CURVE_SAMPLES = 1024;

float interpolate(const std::vector<float> & x, const std::vector<float> & y, float v)
{
    const size_t i = std::upper_bound(x.begin(), x.end(), v) - x.begin();
    if (i == 0)
        return y.front();
    if (i == x.size())
        return y.back();
    return y[i - 1] + (y[i] - y[i - 1]) * (v - x[i - 1]) / (x[i] - x[i - 1]);
}

template <typename T>
bool isIncreasing(const T & x)
{
    return std::adjacent_find(x.begin(), x.end(), std::greater_equal<float>()) == x.end();
}

std::expected<std::shared_ptr<CameraLook>, std::string> makeLook(const CameraLookData & data)
{
    if (data.curve_x.empty() || data.curve_x.size() != data.curve_y.size())
        return std::unexpected("wrong number of values");
    if (!isIncreasing(data.curve_x))
        return std::unexpected("knots must increase");
    auto look = std::make_shared<CameraLook>();
    look->curve.resize(CURVE_SAMPLES);
    for (int i = 0; i < CURVE_SAMPLES; ++i)
    {
        const float root_x = i / (CURVE_SAMPLES - 1.0f);
        look->curve[i] = interpolate(data.curve_x, data.curve_y, root_x * root_x);
    }

    if (data.colour_stage)
    {
        const CameraLookData::ColourStage & stage = *data.colour_stage;
        if (!isIncreasing(stage.saturation_luma))
            return std::unexpected("knots must increase");
        if (stage.luma_weights[1] <= 0.0f)
            return std::unexpected("bad luma weights");
        if (*std::min_element(stage.saturation_gain.begin(), stage.saturation_gain.end()) <= 0.0f)
            return std::unexpected("saturation must be positive");
        auto out = look->stage.begin();
        out = std::copy(stage.luma_weights.begin(), stage.luma_weights.end(), out);
        out = std::copy(stage.chroma_matrix.begin(), stage.chroma_matrix.end(), out);
        out = std::copy(stage.saturation_luma.begin(), stage.saturation_luma.end(), out);
        std::copy(stage.saturation_gain.begin(), stage.saturation_gain.end(), out);
    }
    return look;
}
}

Eigen::Matrix3f forwardMatrixFromSrgb(const Eigen::Matrix3f & camera_to_srgb)
{
    Eigen::Matrix3f srgb_to_pcs;
    srgb_to_pcs << 0.4361f, 0.3851f, 0.1431f,
                   0.2225f, 0.7169f, 0.0606f,
                   0.0139f, 0.0971f, 0.7141f;
    const Eigen::Matrix3f m = srgb_to_pcs * camera_to_srgb;
    const Eigen::Vector3f white = xy2XYZ(D50_white_xy);
    const Eigen::Vector3f sums = m.rowwise().sum();
    return white.cwiseQuotient(sums).asDiagonal() * m;
}

Eigen::Matrix3f colorMatrixFromForward(const Eigen::Matrix3f & forward, float temperature,
    const Eigen::Vector3f & neutral)
{
    const Eigen::Matrix3f to_pcs = BradfordCromaticAdaptationMatrix(
        xy2XYZ(CCT2xy(temperature)), xy2XYZ(D50_white_xy));
    return neutral.asDiagonal() * forward.inverse() * to_pcs;
}

std::expected<CameraProfile, std::string> makeCameraLookProfile(const CameraLookData & data, const CameraProfile & base)
{
    const Eigen::Matrix3f forward = forwardMatrixFromSrgb(data.camera_to_srgb);
    if (!forward.allFinite() || std::abs(forward.determinant()) < 1e-4f)
        return std::unexpected("singular matrix");

    auto look = makeLook(data);
    if (!look)
        return std::unexpected(look.error());
    if (base.calibration_temperatures.size() < base.T_ColorMatrices.size())
        return std::unexpected("the camera has a colour matrix without a temperature");

    CameraProfile result;
    result.name = "Camera look";
    if (data.picture_style)
        result.name += ": " + *data.picture_style;
    if (data.provisional)
        result.name += " (provisional)";
    result.look = *look;
    if (data.hue_sat_map)
        result.hue_sat_map.push_back(*data.hue_sat_map);
    result.calibration_temperatures = base.calibration_temperatures;
    for (size_t i = 0; i < base.T_ColorMatrices.size(); ++i)
    {
        const float temperature = base.calibration_temperatures[i];
        if (temperature <= 0.0f)
            return std::unexpected("the camera has an unknown calibration temperature");
        const Eigen::Vector3f neutral = base.T_ColorMatrices[i] * xy2XYZ(CCT2xy(temperature));
        result.T_ColorMatrices.push_back(colorMatrixFromForward(forward, temperature, neutral));
        result.T_ForwardMatrices.push_back(forward);
        result.T_CameraCalibrations.push_back(Eigen::Matrix3f::Identity());
    }
    result.T_AB = Eigen::Matrix3f::Identity();
    result.total_baseline_exposure = 0.0f;
    return result;
}
}
