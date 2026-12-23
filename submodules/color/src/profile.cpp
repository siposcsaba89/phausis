#include "color/profile.h"

#include <bit>
#include <cassert>
#include <charconv>
#include <format>
#include "color/conversion.h"

namespace color
{
///pro photo pcs matrix
const static Eigen::Matrix3f T_ProPhotoRGB_PCS_matrix = (Eigen::Matrix3f() <<
                                                         0.7977f, 0.1352f, 0.0313f,
                                                         0.2880f, 0.7119f, 0.0001f,
                                                         0.0000f, 0.0000f, 0.8249f).finished();

//final srgb machint
const static Eigen::Matrix3f T_sRGB_PCS_matrix = (Eigen::Matrix3f() <<
                                                  0.4361f, 0.3851f, 0.1431f, // srgb matrix
                                                  0.2225f, 0.7169f, 0.0606f,
                                                  0.0139f, 0.0971f, 0.7141f).finished();


namespace
{
class ContentHash
{
public:
    void add(uint32_t value)
    {
        for (int shift = 0; shift < 32; shift += 8)
            m_hash = (m_hash ^ ((value >> shift) & 0xff)) * 0x100000001b3u;
    }
    void add(float value) { add(std::bit_cast<uint32_t>(value)); }
    void add(const Eigen::Matrix3f & matrix)
    {
        for (float value : matrix.reshaped())
            add(value);
    }
    void add(const HueSatMap & map)
    {
        for (uint32_t value : {map.hue_divisions, map.sat_divisions, map.val_divisions, map.hue_step, map.val_step})
            add(value);
        add(map.deltas);
    }
    void add(const HueSatMap::HSBModify & delta)
    {
        add(delta.hue_shift);
        add(delta.sat_scale);
        add(delta.val_scale);
    }
    template <typename T>
    void add(const std::vector<T> & values)
    {
        add(static_cast<uint32_t>(values.size()));
        for (const T & value : values)
            add(value);
    }
    uint64_t value() const { return m_hash; }
private:
    uint64_t m_hash = 0xcbf29ce484222325u;
};
}

std::string toString(const ProfileId & id)
{
    return id.name + "@" + std::to_string(id.version);
}

std::expected<ProfileId, std::string> parseProfileId(std::string_view text)
{
    const size_t separator = text.rfind('@');
    if (separator == std::string_view::npos)
        return std::unexpected("a profile is written as name@version");
    if (separator == 0)
        return std::unexpected("the profile has no name");
    const std::string_view digits = text.substr(separator + 1);
    ProfileId id{std::string(text.substr(0, separator))};
    const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), id.version);
    if (error != std::errc() || end != digits.data() + digits.size() || id.version < 0)
        return std::unexpected("the profile version is not a valid number");
    return id;
}

ProfileId contentId(const CameraProfile & profile)
{
    ContentHash hash;
    hash.add(profile.T_ColorMatrices);
    hash.add(profile.T_CameraCalibrations);
    hash.add(profile.T_ForwardMatrices);
    hash.add(profile.T_AB);
    hash.add(profile.calibration_temperatures);
    hash.add(profile.hue_sat_map);
    hash.add(profile.look_table ? 1u : 0u);
    if (profile.look_table)
        hash.add(*profile.look_table);
    hash.add(profile.look ? 1u : 0u);
    if (profile.look)
    {
        hash.add(profile.look->curve);
        for (float value : profile.look->stage)
            hash.add(value);
    }
    hash.add(profile.total_baseline_exposure);
    return {std::format("embedded-{:016x}", hash.value()), 1};
}

ColorTemperature asShotWhiteBalance(const std::optional<Eigen::Vector3f> & neutral, const CameraProfile & profile)
{
    const ColorTemperature fallback = ColorParameters().color_temprature;
    if (!neutral)
        return fallback;
    const ColorTemperature result = cameraNeutralToXy(*neutral,
                                                      profile.T_ColorMatrices[0], profile.T_ColorMatrices[1],
                                                      profile.calibration_temperatures[0],
                                                      profile.calibration_temperatures[1]);
    return std::isfinite(result.temperature()) && std::isfinite(result.tint()) ? result : fallback;
}

float illuminantToTemperature(uint32_t illuminant)
{
    switch (illuminant)
    {
    case LIGHT_SOURCE_StandardLightA:
    case LIGHT_SOURCE_Tungsten: return 2850.0;
    case LIGHT_SOURCE_ISOStudioTungsten: return 3200.0;
    case LIGHT_SOURCE_D50: return 5000.0;
    case LIGHT_SOURCE_D55:
    case LIGHT_SOURCE_Daylight:
    case LIGHT_SOURCE_FineWeather:
    case LIGHT_SOURCE_Flash:
    case LIGHT_SOURCE_StandardLightB: return 5500.0;
    case LIGHT_SOURCE_D65:
    case LIGHT_SOURCE_StandardLightC:
    case LIGHT_SOURCE_CloudyWeather: return 6500.0;
    case LIGHT_SOURCE_D75:
    case LIGHT_SOURCE_Shade: return 7500.0;
    case LIGHT_SOURCE_DaylightFluorescent: return (5700.0 + 7100.0) * 0.5;
    case LIGHT_SOURCE_DayWhiteFluorescent: return (4600.0 + 5500.0) * 0.5;
    case LIGHT_SOURCE_CoolWhiteFluorescent:
    case LIGHT_SOURCE_Fluorescent: return (3800.0 + 4500.0) * 0.5;
    case LIGHT_SOURCE_WhiteFluorescent: return (3250.0 + 3800.0) * 0.5;
    case LIGHT_SOURCE_WarmWhiteFluorescent: return (2600.0 + 3250.0) * 0.5;
    default: return 0.0;
    }
}

void UserCameraProfile::updateCameraProfile(const CameraProfile & cam_profile,
                                            const Eigen::Vector2f & xy_white)
{
    this->color_params.color_temprature = ColorTemperature(xy_white);
    updateCameraProfile(cam_profile);
}

void UserCameraProfile::updateCameraProfile(const CameraProfile & cam_profile,
                                            const Eigen::Vector3f & cam_neutral)
{
    auto xy_white = cameraNeutralToXy(cam_neutral,
                                           cam_profile.T_ColorMatrices[0], cam_profile.T_ColorMatrices[1],
                                           cam_profile.calibration_temperatures[0],
                                           cam_profile.calibration_temperatures[1]);

    this->color_params.color_temprature = ColorTemperature(xy_white);
    updateCameraProfile(cam_profile);
}

void UserCameraProfile::updateCameraProfile(const CameraProfile & cam_profile)
{
    camera_profile = &cam_profile;
    Eigen::Vector2f xy_white = color_params.color_temprature.xyWite();

    // Weight of calibration set 0 (the lower temperature after raw_light's reordering),
    // as in dng_color_spec / dng_camera_profile::HueSatMapForWhite_Dual. When the two
    // calibration temperatures are unusable or equal, the SDK treats the profile as
    // single-illuminant and uses only the first set.
    const float temp0 = cam_profile.calibration_temperatures[0];
    const float temp1 = cam_profile.calibration_temperatures[1];
    float alpha = 1.0f;
    if (temp0 > 0.0f && temp1 > 0.0f && temp0 != temp1)
    {
        alpha = findLinearInterpolationCoefficient(
            temp0,
            temp1,
            color_params.color_temprature.temperature());
    }

    T_CM_I = alpha * cam_profile.T_ColorMatrices[0] +
        (1 - alpha)* cam_profile.T_ColorMatrices[1];
    if (!cam_profile.T_ForwardMatrices.empty())
        T_FM_I = alpha * cam_profile.T_ForwardMatrices[0] +
        (1 - alpha)* cam_profile.T_ForwardMatrices[1];
    //if (!prof.T_RM.empty())
    //    cam_profile.T_RM_I = alpha * prof.T_RM[0] + (1 - alpha)* prof.T_RM[1];
    T_CC_I = alpha * cam_profile.T_CameraCalibrations[0] +
        (1 - alpha)* cam_profile.T_CameraCalibrations[1];

    camera_white = T_CM_I * xy2XYZ(xy_white);

    float white_scale = 1.0f / camera_white.maxCoeff();
    camera_white(0) = std::clamp(white_scale * camera_white(0), 0.0001f, 1.0f);
    camera_white(1) = std::clamp(white_scale * camera_white(1), 0.0001f, 1.0f);
    camera_white(2) = std::clamp(white_scale * camera_white(2), 0.0001f, 1.0f);
    //0.3457, 0.3585 D50 coord
    Eigen::Matrix3f T_D50_PCS = BradfordCromaticAdaptationMatrix(
        xy2XYZ(D50_white_xy),
        xy2XYZ(xy_white)
    );
    T_Cam_PCS = T_CM_I * T_D50_PCS;

    float s = 1.0f / (T_Cam_PCS * xy2XYZ(D50_white_xy)).maxCoeff();
    T_Cam_PCS = s * T_Cam_PCS;

    if (!cam_profile.T_ForwardMatrices.empty())
    {
        Eigen::Matrix3f individual_ref = (cam_profile.T_AB * T_CC_I).inverse();
        Eigen::Vector3f ref_cam_white = individual_ref * camera_white;
        T_PCS_Cam = T_FM_I * ref_cam_white.asDiagonal().inverse() * individual_ref;
    }
    else
    {
        T_PCS_Cam = T_Cam_PCS.inverse();
    }

    Eigen::Matrix3f  T_ProPhotoRGB_PCS = T_Matrix_PCS(T_ProPhotoRGB_PCS_matrix);
    T_RGB_Cam = T_ProPhotoRGB_PCS * T_PCS_Cam;

    // dng_hue_sat_map::Interpolate (map1, map2, weight1): weight1 >= 1 -> map1,
    // weight1 <= 0 -> map2, otherwise weight1 * map1 + (1 - weight1) * map2.
    // hue_sat_map[i] pairs with calibration_temperatures[i] (raw_light swaps them together).
    if (!cam_profile.hue_sat_map.empty())
    {
        if (alpha >= 1.0f || cam_profile.hue_sat_map.size() < 2)
        {
            hue_sat_map_I = cam_profile.hue_sat_map[0];
        }
        else if (alpha <= 0.0f)
        {
            hue_sat_map_I = cam_profile.hue_sat_map[1];
        }
        else if (cam_profile.hue_sat_map[0].hue_divisions != cam_profile.hue_sat_map[1].hue_divisions ||
                 cam_profile.hue_sat_map[0].sat_divisions != cam_profile.hue_sat_map[1].sat_divisions ||
                 cam_profile.hue_sat_map[0].val_divisions != cam_profile.hue_sat_map[1].val_divisions ||
                 cam_profile.hue_sat_map[0].deltas.size() != cam_profile.hue_sat_map[1].deltas.size())
        {
            // The SDK rejects such a profile (DNG_REQUIRE); don't blend mismatched tables.
            assert(false && "map1 and map2 have different sizes");
            hue_sat_map_I = cam_profile.hue_sat_map[0];
        }
        else // Both maps must be valid if we are using both.
        {
            auto & m1 = cam_profile.hue_sat_map[0];
            auto & m2 = cam_profile.hue_sat_map[1];

            hue_sat_map_I = m1;
            float w1 = (float)alpha;
            float w2 = 1.0f - w1;

            size_t count = m1.deltas.size();

            for (size_t i = 0; i < count; ++i)
            {
                hue_sat_map_I.deltas[i].hue_shift =
                    w1 * m1.deltas[i].hue_shift +
                    w2 * m2.deltas[i].hue_shift;

                hue_sat_map_I.deltas[i].sat_scale =
                    w1 * m1.deltas[i].sat_scale +
                    w2 * m2.deltas[i].sat_scale;

                hue_sat_map_I.deltas[i].val_scale =
                    w1 * m1.deltas[i].val_scale +
                    w2 * m2.deltas[i].val_scale;
            }

        }

    }


    //calc_exposure = color_params.exposure + cam_profile.total_baseline_exposure -
    //    (std::log(color_params.gain) / std::log(2.0f));
    //white = 1.0f / std::pow(2.0f, std::max(-10.0f, calc_exposure));
    //
    //black = color_params.shadows * color_params.shadow_scale * color_params.gain * 0.001f;
    //black = std::min(black, 0.99f * white);


    T_Final_RGB = T_Matrix_PCS(T_sRGB_PCS_matrix) * T_ProPhotoRGB_PCS.inverse();
}
float UserCameraProfile::black() const
{
    ColorParameters params = color_params;
    if (camera_profile->look)
        params.shadows -= ColorParameters().shadows; // the fitted curve already contains the default black point
    return params.calculateBlack(camera_profile->total_baseline_exposure);
}
float UserCameraProfile::white() const
{
    return color_params.calculateWhite(camera_profile->total_baseline_exposure);
}
float UserCameraProfile::exposure() const
{
    return color_params.calculateExposure(camera_profile->total_baseline_exposure);
}
}
