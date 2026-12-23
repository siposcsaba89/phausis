#pragma once

// Included by the tests and by print_before_move_values.cpp, which is compiled against CVLight commit 612adab.
// The includer defines the namespace alias "code" and the functions update() and lookProfile().

#include <initializer_list>
#include <string>
#include <utility>
#include <vector>
#include <Eigen/Dense>

namespace before_move
{
struct LookInput
{
    std::vector<float> matrix;
    std::vector<float> curve_x;
    std::vector<float> curve_y;
    std::vector<float> luma_weights;
    std::vector<float> chroma_matrix;
    std::vector<float> saturation_luma;
    std::vector<float> saturation_gain;
    std::vector<uint32_t> map_size;
    std::vector<float> map_values;
};

void update(code::UserCameraProfile & user, const code::CameraProfile & profile);
void update(code::UserCameraProfile & user, const code::CameraProfile & profile, const Eigen::Vector2f & xy_white);
void update(code::UserCameraProfile & user, const code::CameraProfile & profile, const Eigen::Vector3f & neutral);
code::CameraProfile lookProfile(const LookInput & input, const code::CameraProfile & base);

using Values = std::vector<float>;
using Cases = std::vector<std::pair<std::string, Values>>;

inline Eigen::Matrix3f matrix(std::initializer_list<float> rows)
{
    return Eigen::Map<const Eigen::Matrix<float, 3, 3, Eigen::RowMajor>>(rows.begin());
}

inline void add(Values & values, float value)
{
    values.push_back(value);
}

template <typename T>
void add(Values & values, const Eigen::MatrixBase<T> & m)
{
    for (int row = 0; row < m.rows(); ++row)
        for (int column = 0; column < m.cols(); ++column)
            values.push_back(m(row, column));
}

inline void add(Values & values, const code::ColorTemperature & t)
{
    values.insert(values.end(), {t.temperature(), t.tint()});
}

inline void add(Values & values, const code::HueSatMap & map)
{
    for (uint32_t size : {map.hue_divisions, map.sat_divisions, map.val_divisions, map.hue_step, map.val_step})
        values.push_back(float(size));
    for (const auto & delta : map.deltas)
        values.insert(values.end(), {delta.hue_shift, delta.sat_scale, delta.val_scale});
}

inline std::vector<float> mapValues(uint32_t count, float hue, float saturation, float value)
{
    std::vector<float> values;
    for (uint32_t i = 0; i < count; ++i)
        values.insert(values.end(), {hue * (float(i * 7 % 11) - 5.0f),
                                     1.0f + saturation * (float(i * 5 % 13) - 6.0f),
                                     1.0f + value * (float(i * 3 % 7) - 3.0f)});
    return values;
}

inline code::HueSatMap hueSatMap(uint32_t hues, uint32_t saturations, uint32_t brightnesses,
                                 float hue, float saturation, float value)
{
    code::HueSatMap map;
    map.hue_divisions = hues;
    map.sat_divisions = saturations;
    map.val_divisions = brightnesses;
    map.hue_step = saturations;
    map.val_step = saturations * hues;
    const std::vector<float> values = mapValues(hues * saturations * brightnesses, hue, saturation, value);
    map.deltas.resize(values.size() / 3);
    for (size_t i = 0; i < map.deltas.size(); ++i)
    {
        map.deltas[i].hue_shift = values[i * 3];
        map.deltas[i].sat_scale = values[i * 3 + 1];
        map.deltas[i].val_scale = values[i * 3 + 2];
        map.deltas[i].tmp_val = 0.0f;
    }
    return map;
}

inline code::CameraProfile dngProfile()
{
    code::CameraProfile profile;
    profile.calibration_temperatures = {code::illuminantToTemperature(code::LIGHT_SOURCE_StandardLightA),
                                        code::illuminantToTemperature(code::LIGHT_SOURCE_D65)};
    profile.T_ColorMatrices = {
        matrix({0.8541f, -0.3012f, 0.0287f, -0.4418f, 1.2106f, 0.2609f, -0.0521f, 0.1403f, 0.6687f}),
        matrix({0.7377f, -0.0742f, -0.0998f, -0.4235f, 1.1981f, 0.2549f, -0.0673f, 0.1918f, 0.5538f})};
    profile.T_ForwardMatrices = {
        matrix({0.7763f, 0.0065f, 0.1815f, 0.2364f, 0.8351f, -0.0715f, -0.0059f, -0.4228f, 1.2538f}),
        matrix({0.7464f, 0.1044f, 0.1135f, 0.2648f, 0.9173f, -0.1820f, 0.0113f, -0.2154f, 1.0292f})};
    profile.T_CameraCalibrations = {
        matrix({1.0103f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.9871f}),
        matrix({0.9921f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0214f})};
    profile.T_AB = matrix({1.02f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.97f});
    profile.total_baseline_exposure = 0.35f;
    profile.hue_sat_map = {hueSatMap(6, 4, 2, 1.7f, 0.031f, 0.013f), hueSatMap(6, 4, 2, -0.9f, 0.017f, -0.021f)};
    return profile;
}

inline Values userValues(const code::UserCameraProfile & user, bool forward, bool map)
{
    Values values;
    add(values, user.color_params.color_temprature);
    add(values, user.T_CM_I);
    add(values, user.T_CC_I);
    if (forward)
        add(values, user.T_FM_I);
    add(values, user.camera_white);
    add(values, user.T_Cam_PCS);
    add(values, user.T_PCS_Cam);
    add(values, user.T_RGB_Cam);
    add(values, user.T_Final_RGB);
    values.insert(values.end(), {user.exposure(), user.white(), user.black()});
    if (map)
        add(values, user.hue_sat_map_I);
    return values;
}

inline void addProfileCases(Cases & cases, const std::string & name, const code::CameraProfile & profile)
{
    const bool forward = !profile.T_ForwardMatrices.empty(), map = !profile.hue_sat_map.empty();
    const auto user = [] {
        code::UserCameraProfile result;
        result.color_params.gain = 0.8f;
        result.color_params.shadow_scale = 0.9f;
        result.color_params.shadows = 12.0f;
        result.color_params.exposure = 0.4f;
        return result;
    };
    const std::vector<std::pair<float, float>> lights = {
        {2300.0f, 0.0f}, {2850.0f, 8.0f}, {3400.0f, -12.0f}, {4300.0f, 0.0f}, {5500.0f, 21.0f},
        {6499.0f, 0.0f}, {6500.0f, 0.0f}, {9000.0f, -7.0f}};
    for (const auto & [temperature, tint] : lights)
    {
        code::UserCameraProfile u = user();
        u.color_params.color_temprature.setTempTint(temperature, tint);
        update(u, profile);
        cases.emplace_back(name + " at " + std::to_string(int(temperature)) + " K", userValues(u, forward, map));
    }
    // none near 3100 K, where the old table of temperatures had a wrong entry
    const std::vector<Eigen::Vector3f> neutrals = {
        {0.56f, 1.0f, 0.55f}, {0.47f, 1.0f, 0.68f}, {0.41f, 1.0f, 0.79f}};
    for (size_t i = 0; i < neutrals.size(); ++i)
    {
        code::UserCameraProfile u = user();
        update(u, profile, neutrals[i]);
        cases.emplace_back(name + " with neutral " + std::to_string(i), userValues(u, forward, map));
    }
    code::UserCameraProfile u = user();
    update(u, profile, Eigen::Vector2f(0.3805f, 0.3769f));
    cases.emplace_back(name + " with xy", userValues(u, forward, map));
}

inline LookInput lookInput()
{
    return {{1.7f, -0.9f, 0.2f, -0.3f, 1.6f, -0.3f, -0.1f, -0.4f, 1.5f},
            {0.0f, 0.001f, 0.01f, 0.18f, 0.5f, 0.9f},
            {0.0f, 0.004f, 0.06f, 0.47f, 0.81f, 0.98f},
            {0.28f, 0.61f, 0.11f},
            {1.08f, 0.07f, -0.04f, 0.93f},
            {0.0f, 0.15f, 0.35f, 0.6f, 0.85f, 1.0f},
            {0.7f, 0.95f, 1.1f, 1.15f, 1.02f, 0.8f},
            {3, 2, 2},
            mapValues(12, 2.3f, 0.02f, 0.01f)};
}

inline void addConversionCases(Cases & cases)
{
    const std::vector<Eigen::Vector2f> whites = {
        {0.3127f, 0.3290f}, {0.3457f, 0.3585f}, {0.44757f, 0.40745f}, {0.2807f, 0.2884f}, {0.5267f, 0.4133f}};
    Values xy, cct, adaptation;
    for (const Eigen::Vector2f & white : whites)
    {
        add(xy, code::xy2XYZ(white));
        add(xy, code::XYZ2xy(code::xy2XYZ(white) * 0.7f));
        add(cct, code::xy2CCT(white));
        add(adaptation, code::BradfordCromaticAdaptationMatrix(code::xy2XYZ(white), code::xy2XYZ(code::D50_white_xy)));
        add(adaptation, code::BradfordCromaticAdaptationMatrix(code::xy2XYZ(code::D50_white_xy), code::xy2XYZ(white)));
    }
    add(xy, code::xy2XYZ({0.7f, 0.6f}));
    add(xy, code::xy2XYZ({0.0f, 0.0f}));
    add(xy, code::XYZ2xy({0.0f, 0.0f, 0.0f}));
    for (float t : {1000.0f, 1600.0f, 2000.0f, 2222.0f, 2850.0f, 3999.0f, 4000.0f, 5500.0f, 6500.0f, 15000.0f, 20000.0f})
        add(cct, code::CCT2xy(t));
    cases.emplace_back("xy and XYZ", xy);
    cases.emplace_back("correlated colour temperature", cct);
    cases.emplace_back("Bradford", adaptation);

    Values hsv;
    for (float r : {0.0f, 0.2f, 0.7f, 1.0f})
        for (float g : {0.0f, 0.3f, 0.7f, 1.3f})
            for (float b : {0.0f, 0.1f, 0.7f, 0.9f})
            {
                const Eigen::Vector3f converted = code::rgb2hsv({r, g, b});
                add(hsv, converted);
                add(hsv, code::hsv2rgb(converted));
            }
    add(hsv, code::hsv2rgb({-0.5f, 0.6f, 0.8f}));
    add(hsv, code::hsv2rgb({6.5f, 0.6f, 0.8f}));
    cases.emplace_back("HSV", hsv);

    Values pcs;
    for (const Eigen::Matrix3f & m : dngProfile().T_ForwardMatrices)
        add(pcs, code::T_Matrix_PCS(m));
    cases.emplace_back("RGB to PCS", pcs);

    Values share;
    for (float t : {2000.0f, 2850.0f, 2851.0f, 4000.0f, 6499.0f, 6500.0f, 8000.0f})
        for (const auto & [first, second] : std::vector<std::pair<float, float>>{
                 {2850.0f, 6500.0f}, {5000.0f, 5000.0f}, {0.0f, 6500.0f}, {2850.0f, 0.0f}})
            add(share, code::findLinearInterpolationCoefficient(first, second, t));
    cases.emplace_back("share of the first illuminant", share);
}

inline void addTemperatureCases(Cases & cases)
{
    Values to_xy, from_xy, illuminants;
    for (float temperature : {1000.0f, 1700.0f, 2850.0f, 4200.0f, 5500.0f, 6504.0f, 12000.0f, 50000.0f, 200000.0f})
        for (float tint : {-150.0f, -20.0f, 0.0f, 35.0f, 150.0f})
        {
            const Eigen::Vector2f xy = code::ColorTemperature(temperature, tint).xyWite();
            add(to_xy, xy);
            add(from_xy, code::ColorTemperature(xy));
        }
    for (uint32_t illuminant = 0; illuminant < 256; ++illuminant)
        add(illuminants, code::illuminantToTemperature(illuminant));
    cases.emplace_back("temperature to xy", to_xy);
    cases.emplace_back("xy to temperature", from_xy);
    cases.emplace_back("illuminants", illuminants);
}

inline void addToneCases(Cases & cases)
{
    Values exposure;
    for (float ev : {-4.0f, -1.0f, 0.0f, 0.7f, 3.0f})
        for (float shadows : {0.0f, 5.0f, 100.0f, 5000.0f})
            for (float gain : {0.5f, 1.0f, 2.4f})
            {
                code::ColorParameters p;
                p.exposure = ev;
                p.shadows = shadows;
                p.gain = gain;
                p.shadow_scale = 0.9f;
                exposure.insert(exposure.end(), {p.calculateExposure(0.35f), p.calculateWhite(0.35f), p.calculateBlack(0.35f)});
            }
    cases.emplace_back("exposure, white and black", exposure);

    const float * table = code::getDefaultToneTableData();
    cases.emplace_back("default tone table", Values(table, table + code::getDefaultToneTableSize() / sizeof(float)));

    const std::vector<std::vector<Eigen::Vector2f>> curves = {
        {{0.1f, 0.0f}, {0.9f, 1.0f}},
        {{0.0f, 0.1f}, {0.4f, 0.7f}, {1.0f, 0.9f}},
        {{0.7f, 0.85f}, {1.0f, 1.0f}, {0.0f, 0.0f}, {0.25f, 0.15f}, {0.5f, 0.55f}}};
    for (size_t i = 0; i < curves.size(); ++i)
    {
        code::TableF lut;
        code::calculateLookUpTable(curves[i], lut);
        cases.emplace_back("curve " + std::to_string(i), lut.table_data);
    }
}

inline void addProfiles(Cases & cases)
{
    code::CameraProfile profile = dngProfile();
    addProfileCases(cases, "DNG", profile);
    profile.T_ForwardMatrices.clear();
    addProfileCases(cases, "DNG without forward matrices", profile);
    profile = dngProfile();
    profile.hue_sat_map.pop_back();
    addProfileCases(cases, "DNG with one map", profile);
    profile = dngProfile();
    profile.calibration_temperatures[1] = profile.calibration_temperatures[0];
    addProfileCases(cases, "DNG with one illuminant", profile);

    const code::CameraProfile look = lookProfile(lookInput(), dngProfile());
    Values values(look.look->curve);
    values.insert(values.end(), look.look->stage.begin(), look.look->stage.end());
    cases.emplace_back("look", values);
    addProfileCases(cases, "look", look);
}

inline Cases allCases()
{
    Cases cases;
    addConversionCases(cases);
    addTemperatureCases(cases);
    addToneCases(cases);
    addProfiles(cases);
    return cases;
}
}
