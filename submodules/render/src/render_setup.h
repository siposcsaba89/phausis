#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>
#include <model/image.h>
#include <model/photo.h>
#include <model/edit.h>
#include <model/render.h>
#include <napalm/napalm.h>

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

/// The settings for light and colour that the tone step applies, from -1 to 1.
struct LightSetup
{
    float contrast = 0.0f;
    float highlights = 0.0f;
    float shadows = 0.0f;
    float whites = 0.0f;
    float vibrance = 0.0f;
    float saturation = 0.0f;
    float exposure = 1.0f; /// the factor that the user has set, for the areas

    /// They depend on the brightness of the area around a pixel.
    bool usesBase() const { return highlights != 0.0f || shadows != 0.0f; }
};

/// One gradient, see local_steps.h.
struct Gradient
{
    enum Kind { Linear, Radial, Outside };

    Kind kind = Linear;
    std::array<float, 6> place{}; /// two rows of a matrix from pixels of the whole output. 0 to 1 is the way from the start to the end, or the radius
    float inner = 0.0f; /// where the transition starts, it is 1 wide
    model::LocalSettings added; /// all but the exposure from -1 to 1
};

/// What a pixel needs to calculate its own numbers, because gradients add to the global settings.
struct LocalSetup
{
    std::vector<Gradient> gradients; /// at least one
    LightSetup light; /// the global one, also when it changes nothing
    float stops = 0.0f; /// the global exposure
    float black_of_user = 0.0f;
    float black_of_profile = 0.0f; /// this part gets smaller with an exposure below 0

    bool usesBase() const;
    bool movesWhite() const; /// not every pixel has the same white
};

/// What the kernels need for one image.
struct RenderSetup
{
    model::Size output_size;
    model::OutputFormat format = model::OutputFormat::Rgba8;

    model::Spots spots;
    Matrix output_to_sensor{}; /// in pixels, which have their centres at 0.5, without the distortion
    int32_t halvings = 0; /// how often to halve the photo first, so that few of its pixels are read for each output pixel
    std::optional<color::Distortion> distortion;
    std::optional<color::Fringes> fringes;
    std::optional<color::Vignetting> vignetting;
    std::optional<color::GainMap> gains;
    std::shared_ptr<const color::GainTable> gain_table; /// can be null
    Matrix camera_to_pro_photo{};
    std::array<float, 3> camera_white{1.0f, 1.0f, 1.0f}; /// what the matrix turns into white
    bool keeps_hue = false; /// of colours above white, instead of clipping each channel
    bool removes_purple = false; /// of the lens next to very bright areas
    std::optional<HueSatTable> hue_sat_map;
    float blown = 1.0f; /// the white of the camera after the exposure, 1 is the white of the picture
    float black = 0.0f; /// share of the exposed white that is taken away
    std::optional<HueSatTable> look_table;

    std::optional<LightSetup> light; /// empty: nothing to change
    std::optional<LocalSetup> local; /// empty: no gradient changes anything
    std::vector<float> look_curve; /// empty: the profile has no camera look
    std::vector<float> look_stage;
    std::vector<float> tone_curve; /// from linear to linear light, not used with a camera look
    std::vector<float> user_curve; /// for the display values; empty: nothing to change
    Matrix pro_photo_to_output{};
    std::vector<float> output_space; /// from linear sRGB, for to_output_space() in tone_wide.cl; empty: the output is sRGB
};

/// The parts of a setup that depend on how the photo is stored.
struct WhiteSetup
{
    std::array<float, 11> camera_white{}; /// for clipToWhite(), readWithoutPurple() and photoColour() in hsv_map_correct.cl
    Matrix camera_to_pro_photo{};
    float exposure = 1.0f; /// the factor from the colours of the matrix to the exposed ones
    float limit = 1.0f; /// up to which multiple of white the photo is read
    float headroom = 1.0f; /// how far above white the colours can be when highlights below 0 darkens them
};

/// Up to which multiple of white the photo holds real colours, 1 without rebuilt highlights.
float photoHeadroom(const RenderSetup & setup, const std::array<float, 3> & photo_scales);

/// The photo stores stored_black for black. Its colours are multiplied by the scales, which leaves room above white for rebuilt highlights. Negative
/// exposure uses this room: the photo is read up to the light that becomes white.
/// Highlights below 0 opens the rest of the room, and also what a positive exposure put above white.
WhiteSetup whiteSetup(const RenderSetup & setup, const std::array<float, 3> & photo_scales, float stored_black = 0.0f);

/// For applyLight() in tone_steps.h. Empty when there is nothing to change and there are no gradients.
std::vector<float> lightNumbers(const RenderSetup & setup, float headroom);

/// The list for local_steps.h. Empty without gradients.
std::vector<float> localNumbers(const RenderSetup & setup, const std::array<float, 3> & photo_scales, float limit);

/// With them a photo that is neutral as shot has the same value in every channel, and 1 is its white.
std::array<float, 3> baseScales(const std::array<float, 3> & multipliers, const std::array<float, 3> & photo_scales);

/// For readBase() in hsv_map_correct.cl.
std::vector<float> baseNumbers(const RenderSetup & setup, const napalm::ImgRegion & photo, float limit,
    const std::array<float, 3> & multipliers, const std::array<float, 3> & photo_scales);

/// The request must have passed checkRequest().
RenderSetup prepareRender(const model::RenderRequest & request, const model::PhotoInfo & photo);

/// Make the white of the photo neutral during the demosaic. The largest is 1. They do not depend on the edit.
std::array<float, 3> demosaicMultipliers(const model::PhotoInfo & photo);

size_t pixelSize(model::OutputFormat format);
}
