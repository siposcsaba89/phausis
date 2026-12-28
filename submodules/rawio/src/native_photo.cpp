#include "native_photo.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <span>
#include <utility>
#include <color/camera_look.h>
#include <color/levels.h>
#include <color/mosaic.h>
#include "capture.h"
#include "failure.h"
#include "jpeg.h"
#include "preview_choice.h"

namespace rawio
{
namespace
{
const float WARM_TEMPERATURE = 3000.0f;
const float DAYLIGHT_TEMPERATURE = 6500.0f;
const float UNKNOWN_TEMPERATURE = 5000.0f;

/// For Canon cameras that camera_matrices.cpp of rawdecode does not list. Fitted with tools/profile_fit from six EOS
/// 77D/800D photos. The camera looks of the 77D, 800D and 700D depend on it.
const std::array<float, 9> FALLBACK_MATRIX{{1.68522f, -0.93164f, 0.24642f,
                                            -0.27098f, 1.63978f, -0.36881f,
                                            -0.06802f, -0.39439f, 1.46240f}};

class ReaderSource : public rawdecode::Source
{
public:
    explicit ReaderSource(const model::FileReader & file) : m_file(file) {}
    uint64_t size() const override { return m_file.size(); }
    bool read(uint64_t offset, std::span<uint8_t> out) override
    {
        const auto count = m_file.read(offset, std::as_writable_bytes(out));
        return count && *count == out.size();
    }
private:
    const model::FileReader & m_file;
};

model::ErrorCode toErrorCode(rawdecode::Status status)
{
    switch (status)
    {
    case rawdecode::Status::NotRecognised:
    case rawdecode::Status::Unsupported: return model::ErrorCode::Unsupported;
    case rawdecode::Status::OpenFailed:
    case rawdecode::Status::ReadFailed:
    case rawdecode::Status::OutOfMemory: return model::ErrorCode::IoFailure;
    default: return model::ErrorCode::Corrupt;
    }
}

void check(const rawdecode::RawFile & file, rawdecode::Status status)
{
    if (status != rawdecode::Status::Ok)
        throw Failure(toErrorCode(status), file.message());
}

color::MosaicInfo::Pattern patternAt(std::span<const uint8_t, 4> cfa, int x, int y)
{
    const int first = cfa[(y & 1) * 2 + (x & 1)];
    const int right = cfa[(y & 1) * 2 + ((x + 1) & 1)];
    if (first == 0)
        return color::MosaicInfo::PATTERN_RGGB;
    if (first == 2)
        return color::MosaicInfo::PATTERN_BGGR;
    return right == 0 ? color::MosaicInfo::PATTERN_GRBG : color::MosaicInfo::PATTERN_GBRG;
}

color::MosaicInfo mosaicOf(const rawdecode::Info & info)
{
    color::MosaicInfo mosaic;
    mosaic.data_format = color::SampleType::UInt16;
    if (info.cfa_size == 2)
    {
        mosaic.pattern = patternAt(std::span(info.cfa).first<4>(), info.crop.x, info.crop.y);
        return mosaic;
    }
    mosaic.pattern = color::MosaicInfo::PATTERN_XTRANS;
    const int32_t side = color::XTRANS_SIDE;
    for (int32_t y = 0; y < side; ++y)
        for (int32_t x = 0; x < side; ++x)
            mosaic.xtrans[size_t(y * side + x)] = info.cfa[size_t((info.crop.y + y) % side * side + (info.crop.x + x) % side)];
    return mosaic;
}

color::BlackOffsets blackOf(const rawdecode::Info & info)
{
    const int32_t side = info.cfa_size;
    color::BlackOffsets black{.pattern_columns = side, .pattern_rows = side, .pattern = {}};
    for (int32_t y = 0; y < side; ++y)
        for (int32_t x = 0; x < side; ++x)
            black.pattern.push_back(info.black[size_t((info.crop.y + y) % side * side + (info.crop.x + x) % side)]);
    return black;
}

Eigen::Vector3f neutralFromGain(const std::array<float, 3> & gain)
{
    const Eigen::Vector3f neutral(1.0f / gain[0], 1.0f / gain[1], 1.0f / gain[2]);
    return neutral / neutral.maxCoeff();
}

const rawdecode::WhiteBalancePreset & nearestPreset(const std::vector<rawdecode::WhiteBalancePreset> & presets,
    float temperature)
{
    return *std::min_element(presets.begin(), presets.end(),
        [temperature](const rawdecode::WhiteBalancePreset & a, const rawdecode::WhiteBalancePreset & b) {
            return std::abs(1.0f / a.temperature - 1.0f / temperature) <
                std::abs(1.0f / b.temperature - 1.0f / temperature);
        });
}

/// The file tells where a place on the sensor goes. The renderer needs the opposite.
std::optional<color::Distortion> straighten(const rawdecode::LensDistortion & lens, const Eigen::Vector2i & sensor_size)
{
    const int STEPS = 128, HALVINGS = 40;
    const auto to_straight = [&](double r) {
        const double square = r * r;
        return lens.scale * r * (1.0 + square * (lens.terms[0] + square * (lens.terms[1] + square * lens.terms[2])));
    };
    const double corner = sensor_size.cast<double>().norm() / 2.0 / lens.unit;
    for (int step = 1; step <= STEPS; ++step)
        if (!(to_straight(corner * step / STEPS) > to_straight(corner * (step - 1) / STEPS)))
            return std::nullopt;

    const double straight_corner = to_straight(corner);
    std::vector<double> scales{1.0 / lens.scale};
    for (int step = 1; step <= STEPS; ++step)
    {
        const double wanted = straight_corner * step / STEPS;
        double low = 0.0, high = corner;
        for (int i = 0; i < HALVINGS; ++i)
        {
            const double middle = (low + high) / 2.0;
            (to_straight(middle) < wanted ? low : high) = middle;
        }
        scales.push_back(high / wanted);
    }
    const color::Distortion as_in_camera{.unit = straight_corner * lens.unit, .scale = color::fitRadialScale(scales)};
    const std::optional<color::Distortion> filled = color::fillFrame(as_in_camera, sensor_size);
    if (!filled)
        return std::nullopt;
    /// The camera often cuts more than needed, because the corners of the sensor lie outside of the picture of the lens.
    const bool is_inside = filled->scale.coefficients[0] >= as_in_camera.scale.coefficients[0];
    return is_inside ? as_in_camera : filled;
}

color::CameraProfile makeProfile(const rawdecode::Info & info)
{
    color::CameraProfile profile;
    profile.name = info.approximate_colours ? "Built-in (approximate)" : "Built-in";
    const Eigen::Matrix3f forward = color::forwardMatrixFromSrgb(
        Eigen::Map<const Eigen::Matrix<float, 3, 3, Eigen::RowMajor>>(
            (info.has_maker_matrix ? info.maker_matrix : FALLBACK_MATRIX).data()));
    std::vector<std::pair<float, Eigen::Vector3f>> whites(2,
        std::make_pair(UNKNOWN_TEMPERATURE, neutralFromGain(info.wb_gain)));
    bool has_presets = false;
    if (info.wb_presets.size() >= 2)
    {
        const auto & warm = nearestPreset(info.wb_presets, WARM_TEMPERATURE);
        const auto & daylight = nearestPreset(info.wb_presets, DAYLIGHT_TEMPERATURE);
        has_presets = warm.temperature < daylight.temperature;
        if (has_presets)
        {
            whites[0] = std::make_pair(warm.temperature, neutralFromGain(warm.gain));
            whites[1] = std::make_pair(daylight.temperature, neutralFromGain(daylight.gain));
        }
    }
    for (const auto & white : whites)
    {
        profile.calibration_temperatures.push_back(white.first);
        profile.T_ColorMatrices.push_back(info.xyz_to_camera && !has_presets ?
            Eigen::Matrix3f(Eigen::Map<const Eigen::Matrix<float, 3, 3, Eigen::RowMajor>>(info.xyz_to_camera->data())) :
            color::colorMatrixFromForward(forward, white.first, white.second));
        profile.T_ForwardMatrices.push_back(forward);
        profile.T_CameraCalibrations.push_back(Eigen::Matrix3f::Identity());
    }
    profile.T_AB = Eigen::Matrix3f::Identity();
    profile.total_baseline_exposure = info.baseline_exposure;
    return profile;
}
}

std::optional<rawdecode::RawFile> openNative(const model::FileReader & file)
{
    rawdecode::RawFile raw;
    const rawdecode::Status status = raw.open(std::make_unique<ReaderSource>(file));
    if (status == rawdecode::Status::NotRecognised)
        return std::nullopt;
    check(raw, status);
    return raw;
}

model::PhotoInfo nativeInfo(const rawdecode::RawFile & file)
{
    const rawdecode::Info & raw = file.info();
    model::PhotoInfo info;
    info.as_shot_neutral = neutralFromGain(raw.wb_gain);
    info.own_profiles.push_back(makeProfile(raw));
    info.own_profile_is_approximate = true;
    info.colours_are_approximate = raw.approximate_colours;
    info.orientation = nativeOrientation(file);

    info.sensor.size = {raw.width, raw.height};
    info.sensor.mosaic = mosaicOf(raw);
    color::LinearizationInfo & levels = info.sensor.linearization;
    levels.active_area = color::Rect2i(raw.crop.x, raw.crop.y, raw.crop.width, raw.crop.height);
    color::setBlack(levels, blackOf(raw));
    levels.white_level = raw.white;

    if (raw.distortion)
        info.lens.distortion = straighten(*raw.distortion, {raw.crop.width, raw.crop.height});

    info.metadata.make = raw.make;
    info.metadata.model = raw.model;
    info.metadata.lens = raw.lens;
    if (!raw.picture_style.empty())
        info.metadata.picture_style = raw.picture_style;
    info.metadata.tone_adjusted = raw.tone_adjusted;
    info.metadata.has_creative_filter = raw.has_creative_filter;
    info.has_camera_previews = true;
    info.preview_colours = raw.preview_colour_space.transform([](rawdecode::ColourSpace space) {
        return space == rawdecode::ColourSpace::AdobeRgb ? model::PreviewColours::AdobeRgb : model::PreviewColours::Srgb;
    });
    info.metadata.capture_time = parseCaptureTime(raw.capture_time, raw.utc_offset);
    info.metadata.iso = checkedIso(raw.iso.value_or(0));
    info.metadata.shutter_seconds = checkedShutter(raw.shutter_seconds.value_or(0.0));
    info.metadata.aperture = checkedAperture(raw.aperture.value_or(0.0));
    info.metadata.focal_length = checkedFocalLength(raw.focal_length.value_or(0.0));
    return info;
}

std::vector<std::byte> nativeSamples(rawdecode::RawFile & file)
{
    std::vector<std::byte> samples(size_t(file.info().width) * size_t(file.info().height) * sizeof(uint16_t));
    check(file, file.decode(reinterpret_cast<uint16_t *>(samples.data())));
    return samples;
}

color::Orientation nativeOrientation(const rawdecode::RawFile & file)
{
    const int32_t value = file.info().orientation;
    return value >= 1 && value <= 8 ? color::Orientation(value) : color::Orientation::Normal;
}

model::Image nativePreview(rawdecode::RawFile & file, int32_t preferred_width)
{
    std::vector<int32_t> widths;
    for (const rawdecode::Preview & preview : file.info().previews)
        widths.push_back(preview.width);
    const auto chosen = choosePreview(widths, preferred_width);
    if (!chosen)
        throw Failure(model::ErrorCode::NotFound, "the file has no preview");
    std::vector<uint8_t> jpeg;
    check(file, file.readPreview(file.info().previews[*chosen], jpeg));
    return decodeJpeg(jpeg, preferred_width);
}
}
