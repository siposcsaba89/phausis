#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>
#include <model/image.h>
#include <model/render.h>

namespace render
{
using Matrix = std::array<float, 9>; /// row by row

struct HueSatTable
{
    int32_t saturations = 0;
    int32_t hues = 0;
    int32_t values = 0;
    std::vector<float> deltas; /// hue shift, saturation scale, value scale and 0 for each entry

    bool operator==(const HueSatTable &) const = default;
};

/// The exports of today use 16-bit integers between the stages, the previews 32-bit float. Both give slightly different
/// images. Step 11 replaces them with 16-bit float.
enum class StageFormat
{
    Float32,
    UInt16
};

/// What the kernels need for one image.
struct RenderSetup
{
    model::Size output_size;
    model::OutputFormat format = model::OutputFormat::Rgba8;
    StageFormat stage_format = StageFormat::Float32;

    Matrix output_to_sensor{};
    Matrix camera_to_pro_photo{};
    std::optional<HueSatTable> hue_sat_map;
    float white = 1.0f;
    float black = 0.0f;
    std::optional<HueSatTable> look_table;

    float exposure = 0.0f;
    std::vector<float> look_curve; /// empty: the profile has no camera look
    std::vector<float> look_stage;
    std::vector<float> tone_curve;
    Matrix pro_photo_to_output{};
};

/// The part of PhotoInfo that rendering needs.
struct PhotoValues
{
    model::Size size; /// of the active area
    float gain = 1.0f;
    float shadow_scale = 1.0f;
};

/// The request must have passed checkRequest().
RenderSetup prepareRender(const model::RenderRequest & request, const PhotoValues & photo);

size_t pixelSize(model::OutputFormat format);
}
