#include "dng_photo.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <optional>
#include <span>
#include <utility>
#include <dng_camera_profile.h>
#include <dng_exceptions.h>
#include <dng_exif.h>
#include <dng_host.h>
#include <dng_ifd.h>
#include <dng_image.h>
#include <dng_info.h>
#include <dng_linearization_info.h>
#include <dng_mosaic_info.h>
#include <dng_negative.h>
#include <dng_opcode_list.h>
#include <dng_pixel_buffer.h>
#include <dng_shared.h>
#include <dng_stream.h>
#include <dng_tag_types.h>
#include <dng_tag_values.h>
#include <color/levels.h>
#include "capture.h"
#include <dng_corrections.h>
#include <dng_gain_table.h>
#include <failure.h>
#include "preview_choice.h"

namespace rawio
{
namespace
{
const float SINGLE_TEMPERATURE = 5000.0f;
const uint32 RECTANGULAR_LAYOUT = 1;
const float NOISE_OF_BLACK = 1e-4f; /// a share of the other noise, for files that say 0, because the noise model needs some

[[noreturn]] void unsupported(const char * message)
{
    throw Failure(model::ErrorCode::Unsupported, message);
}

[[noreturn]] void corrupt(const char * message)
{
    throw Failure(model::ErrorCode::Corrupt, message);
}

Failure toFailure(const dng_exception & e)
{
    switch (e.ErrorCode())
    {
    case dng_error_memory:
        return {model::ErrorCode::IoFailure, "not enough memory"};
    case dng_error_open_file:
    case dng_error_read_file:
        return {model::ErrorCode::IoFailure, "cannot read the file"};
    case dng_error_not_yet_implemented:
    case dng_error_host_insufficient:
    case dng_error_unsupported_dng:
        return {model::ErrorCode::Unsupported, "this kind of DNG file is not supported"};
    case dng_error_end_of_file:
        return {model::ErrorCode::Corrupt, "the DNG file is cut off"};
    default:
        return {model::ErrorCode::Corrupt, "the DNG file is damaged"};
    }
}

template <typename F>
auto withSdkErrors(F function)
{
    try
    {
        return function();
    }
    catch (const dng_exception & e)
    {
        throw toFailure(e);
    }
}

class ReaderStream : public dng_stream
{
public:
    explicit ReaderStream(const model::FileReader & file) : dng_stream(static_cast<dng_abort_sniffer *>(nullptr), kDefaultBufferSize, 0), m_file(file) {}
protected:
    uint64 DoGetLength() override { return m_file.size(); }
    void DoRead(void * data, uint32 count, uint64 offset) override
    {
        const auto done = m_file.read(offset, {static_cast<std::byte *>(data), count});
        if (!done || *done != count)
            ThrowReadFile();
    }
private:
    const model::FileReader & m_file;
};

void checkIsTiff(const model::FileReader & file)
{
    std::array<char, 4> magic{};
    const size_t count = readPiece(file, 0, std::as_writable_bytes(std::span(magic)));
    if (count == 0)
        corrupt("the file is empty");
    for (const char * known : {"II\x2a\0", "MM\0\x2a", "II\x2b\0", "MM\0\x2b"})
        if (count == magic.size() && std::memcmp(magic.data(), known, magic.size()) == 0)
            return;
    unsupported("this is not a supported raw file");
}

class Dng
{
public:
    explicit Dng(const model::FileReader & file) : m_stream(file)
    {
        checkIsTiff(file);
        m_host.ValidateSizes();
        try
        {
            m_info.Parse(m_host, m_stream);
            m_info.PostParse(m_host);
        }
        catch (const dng_exception & e)
        {
            if (e.ErrorCode() == dng_error_bad_format && !hasDngVersion())
                unsupported("this is not a supported raw file");
            throw;
        }
        if (!hasDngVersion())
            unsupported("this is not a supported raw file");
        if (!m_info.IsValidDNG())
            corrupt("the DNG file is not valid");
    }

    dng_negative & readNegative()
    {
        m_negative.reset(m_host.Make_dng_negative());
        m_negative->Parse(m_host, m_stream, m_info);
        m_negative->PostParse(m_host, m_stream, m_info);
        return *m_negative;
    }

    const dng_ifd & rawIfd() const { return *m_info.fIFD[m_info.fMainIndex]; }

    model::PhotoInfo info();
    std::vector<std::byte> samples();
    model::Image preview(int32_t preferred_width);
private:
    bool hasDngVersion() const { return m_info.fShared.Get() && m_info.fShared->fDNGVersion != 0; }

    DngHost m_host;
    ReaderStream m_stream;
    dng_info m_info;
    std::unique_ptr<dng_negative> m_negative;
};

model::Size sizeOf(const dng_rect & area)
{
    return {int32_t(area.W()), int32_t(area.H())};
}

bool isLinear(const dng_ifd & raw)
{
    return raw.fPhotometricInterpretation == piLinearRaw && raw.fSamplesPerPixel == 3;
}

color::SampleType sampleType(const dng_ifd & raw)
{
    if (raw.fSamplesPerPixel != 1 && !isLinear(raw))
        unsupported("raw files with several samples per pixel are not supported");
    switch (raw.PixelType())
    {
    case ttByte: return color::SampleType::UInt8;
    case ttShort: return color::SampleType::UInt16;
    default: unsupported("this sample type is not supported");
    }
}

color::MosaicInfo::Pattern bayerPattern(const dng_mosaic_info * mosaic)
{
    if (!mosaic || !mosaic->IsColorFilterArray())
        unsupported("DNG files without a colour filter mosaic are not supported");
    if (mosaic->fCFAPatternSize.v != 2 || mosaic->fCFAPatternSize.h != 2 || mosaic->fCFALayout != RECTANGULAR_LAYOUT ||
        mosaic->fColorPlanes != 3)
        unsupported("only sensors with a Bayer mosaic are supported, not X-Trans or others");
    const std::pair<std::array<uint8, 4>, color::MosaicInfo::Pattern> patterns[] = {
        {{0, 1, 1, 2}, color::MosaicInfo::PATTERN_RGGB},
        {{2, 1, 1, 0}, color::MosaicInfo::PATTERN_BGGR},
        {{1, 0, 2, 1}, color::MosaicInfo::PATTERN_GRBG},
        {{1, 2, 0, 1}, color::MosaicInfo::PATTERN_GBRG},
    };
    const auto & cfa = mosaic->fCFAPattern;
    for (const auto & [colours, pattern] : patterns)
        if (colours == std::array<uint8, 4>{cfa[0][0], cfa[0][1], cfa[1][0], cfa[1][1]})
            return pattern;
    unsupported("only Bayer mosaics of red, green and blue are supported");
}

void checkSensor(const dng_ifd & raw, const dng_negative & negative)
{
    if (!isLinear(raw))
        bayerPattern(negative.GetMosaicInfo());
    sampleType(raw);
    if (raw.Bounds().IsEmpty())
        corrupt("the raw image is empty");
}

std::vector<float> readList(const dng_memory_block * list)
{
    if (!list)
        return {};
    const real64 * first = list->Buffer_real64();
    return {first, first + list->LogicalSize() / sizeof(real64)};
}

color::BlackOffsets readBlack(const dng_linearization_info & source)
{
    color::BlackOffsets black{.pattern_columns = int32_t(source.fBlackLevelRepeatCols), .pattern_rows = int32_t(source.fBlackLevelRepeatRows),
        .pattern = {}, .columns = readList(source.fBlackDeltaH.Get()), .rows = readList(source.fBlackDeltaV.Get())};
    for (int32_t row = 0; row < black.pattern_rows; ++row)
        for (int32_t column = 0; column < black.pattern_columns; ++column)
            black.pattern.push_back(float(source.fBlackLevel[row][column][0]));
    return black;
}

color::LinearizationInfo readLevels(const dng_linearization_info * source, model::Size size)
{
    if (!source)
        corrupt("the DNG file has no black and white levels");
    color::LinearizationInfo levels;
    levels.white_level = float(source->fWhiteLevel[0]);
    const dng_rect & area = source->fActiveArea;
    if (area.t < 0 || area.l < 0 || area.b <= area.t || area.r <= area.l || area.b > size.height || area.r > size.width)
        corrupt("the active area of the sensor is not valid");
    levels.active_area = color::Rect2i(area.l, area.t, area.r - area.l, area.b - area.t);
    color::setBlack(levels, readBlack(*source));
    if (!color::areUsable(levels))
        corrupt("the black and white levels are not valid");
    if (const dng_memory_block * table = source->fLinearizationTable.Get())
        levels.linearization_table.assign(table->Buffer_uint16(),
            table->Buffer_uint16() + table->LogicalSize() / sizeof(uint16));
    return levels;
}

/// Of the image that the DNG SDK makes with the levels of each colour applied, only of the active area.
model::SensorInfo linearSensor(const color::Rect2i & area)
{
    model::SensorInfo sensor;
    sensor.size = {area.w, area.h};
    sensor.mosaic = {.pattern = color::MosaicInfo::PATTERN_LINEAR, .data_format = color::SampleType::UInt16};
    sensor.linearization.white_level = 65535.0f;
    sensor.linearization.active_area = color::Rect2i(0, 0, area.w, area.h);
    return sensor;
}

Eigen::Matrix3f toMatrix(const dng_matrix & source)
{
    Eigen::Matrix3f matrix;
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            matrix(row, column) = float(source[row][column]);
    return matrix;
}

color::HueSatMap toHueSatMap(const dng_hue_sat_map & source)
{
    color::HueSatMap map;
    source.GetDivisions(map.hue_divisions, map.sat_divisions, map.val_divisions);
    map.hue_step = map.sat_divisions;
    map.val_step = map.hue_step * map.hue_divisions;
    const dng_hue_sat_map::HSBModify * deltas = source.GetConstDeltas();
    map.deltas.resize(source.DeltasCount());
    for (size_t i = 0; i < map.deltas.size(); ++i)
        map.deltas[i] = {deltas[i].fHueShift, deltas[i].fSatScale, deltas[i].fValScale, 0.0f};
    return map;
}

/// What a profile holds for one of its light sources.
struct Calibration
{
    float temperature = 0.0f;
    Eigen::Matrix3f color_matrix;
    Eigen::Matrix3f camera_calibration = Eigen::Matrix3f::Identity();
    std::optional<Eigen::Matrix3f> forward_matrix;
    std::optional<color::HueSatMap> hue_sat_map;
};

struct CalibrationSource
{
    dng_matrix color_matrix;
    dng_matrix forward_matrix;
    dng_matrix camera_calibration;
    const dng_hue_sat_map & hue_sat_map;
    uint32 illuminant;
};

Calibration readCalibration(CalibrationSource source, const Eigen::Matrix3f & analog_balance, bool use_camera_calibration)
{
    Calibration result;
    result.temperature = color::illuminantToTemperature(source.illuminant);
    if (use_camera_calibration && source.camera_calibration.NotEmpty())
        result.camera_calibration = toMatrix(source.camera_calibration);
    dng_camera_profile::NormalizeColorMatrix(source.color_matrix);
    result.color_matrix = analog_balance * result.camera_calibration * toMatrix(source.color_matrix);
    if (source.forward_matrix.NotEmpty())
    {
        dng_camera_profile::NormalizeForwardMatrix(source.forward_matrix);
        result.forward_matrix = toMatrix(source.forward_matrix);
    }
    if (source.hue_sat_map.IsValid())
        result.hue_sat_map = toHueSatMap(source.hue_sat_map);
    return result;
}

bool usesLinearTables(const dng_camera_profile & profile)
{
    return (!profile.HasHueSatDeltas() || profile.HueSatMapEncoding() == encoding_Linear) &&
        (!profile.HasLookTable() || profile.LookTableEncoding() == encoding_Linear);
}

color::CameraProfile readProfile(const dng_negative & negative, const dng_camera_profile & source)
{
    color::CameraProfile profile;
    profile.T_AB = Eigen::Vector3f(float(negative.AnalogBalance(0)), float(negative.AnalogBalance(1)),
        float(negative.AnalogBalance(2))).asDiagonal();
    profile.total_baseline_exposure = float(negative.TotalBaselineExposure(source.ProfileID()));

    const bool use_camera_calibration = negative.CameraCalibrationSignature() == source.ProfileCalibrationSignature();
    Calibration warm = readCalibration({source.ColorMatrix1(), source.ForwardMatrix1(), negative.CameraCalibration1(),
        source.HueSatDeltas1(), source.CalibrationIlluminant1()}, profile.T_AB, use_camera_calibration);
    Calibration cold = warm;
    if (source.HasColorMatrix2())
        cold = readCalibration({source.ColorMatrix2(), source.ForwardMatrix2(), negative.CameraCalibration2(),
            source.HueSatDeltas2(), source.CalibrationIlluminant2()}, profile.T_AB, use_camera_calibration);

    if (!source.HasColorMatrix2() || warm.temperature <= 0.0f || cold.temperature <= 0.0f)
    {
        warm.temperature = SINGLE_TEMPERATURE;
        cold = warm;
    }
    else if (warm.temperature > cold.temperature)
        std::swap(warm, cold);

    // As in the DNG SDK, a value given for only one light source is used for both.
    const auto complete = [](auto & a, auto & b) {
        if (!a)
            a = b;
        if (!b)
            b = a;
    };
    complete(warm.forward_matrix, cold.forward_matrix);
    complete(warm.hue_sat_map, cold.hue_sat_map);

    for (const Calibration * calibration : {&warm, &cold})
    {
        profile.calibration_temperatures.push_back(calibration->temperature);
        profile.T_ColorMatrices.push_back(calibration->color_matrix);
        profile.T_CameraCalibrations.push_back(calibration->camera_calibration);
        if (calibration->forward_matrix)
            profile.T_ForwardMatrices.push_back(*calibration->forward_matrix);
        if (calibration->hue_sat_map)
            profile.hue_sat_map.push_back(*calibration->hue_sat_map);
    }
    if (source.HasLookTable())
        profile.look_table = std::make_shared<color::HueSatMap>(toHueSatMap(source.LookTable()));
    return profile;
}

/// The Pro mode of Samsung phones. Provisional, see D5 in docs/colour-correctness-plan.md.
bool startsNatural(const dng_ifd & raw, dng_negative & negative, const dng_camera_profile & profile)
{
    const dng_exif * exif = negative.GetExif();
    return exif && exif->fMake.Matches("samsung") && isLinear(raw) && !profile.ToneCurve().IsValid() &&
        !negative.HasProfileGainTableMap() && !profile.HasProfileGainTableMap() &&
        negative.TotalBaselineExposure(profile.ProfileID()) == 0.0;
}

void addProfile(std::vector<color::CameraProfile> & profiles, const dng_ifd & raw, dng_negative & negative,
    const dng_camera_profile & source)
{
    color::CameraProfile standard = readProfile(negative, source);
    if (source.ToneCurve().IsValid())
    {
        profiles.push_back(std::move(standard));
        return;
    }
    color::CameraProfile natural = standard;
    natural.name = "Natural";
    natural.is_natural = true;
    const bool natural_first = startsNatural(raw, negative, source);
    profiles.push_back(natural_first ? natural : standard);
    profiles.push_back(natural_first ? standard : natural);
}

std::vector<color::CameraProfile> readProfiles(const dng_ifd & raw, dng_negative & negative)
{
    std::vector<color::CameraProfile> profiles;
    bool has_other_tables = false;
    for (uint32 i = 0; i < negative.ProfileCount(); ++i)
    {
        const dng_camera_profile & profile = negative.ProfileByIndex(i);
        if (!profile.HasColorMatrix1())
            continue;
        if (usesLinearTables(profile))
            addProfile(profiles, raw, negative, profile);
        else
            has_other_tables = true;
    }
    if (profiles.empty())
        unsupported(has_other_tables ? "the colour tables of this DNG file are not supported" :
            "the DNG file has no colour profile");
    return profiles;
}

std::string text(const dng_string & source)
{
    return source.Get() ? source.Get() : "";
}

std::optional<model::CaptureTime> readTime(const dng_date_time_info & source)
{
    if (!source.IsValid() || source.IsDateOnly())
        return std::nullopt;
    const dng_date_time & time = source.DateTime();
    auto result = checkedTime(int(time.fYear), int(time.fMonth), int(time.fDay), int(time.fHour), int(time.fMinute),
        int(time.fSecond));
    if (result && source.TimeZone().IsValid())
        result->utc_offset = std::chrono::minutes(source.TimeZone().OffsetMinutes());
    return result;
}

void readCapture(const dng_exif & exif, model::Metadata & metadata)
{
    metadata.capture_time = readTime(exif.fDateTimeOriginal);
    if (!metadata.capture_time)
        metadata.capture_time = readTime(exif.fDateTimeDigitized);
    /// The first field has 16 bits in the file. Above that the value is in one of the others.
    uint32 iso = exif.fISOSpeedRatings[0];
    for (const uint32 other : {exif.fRecommendedExposureIndex, exif.fStandardOutputSensitivity, exif.fISOSpeed})
        if ((iso == 0 || iso == 0xFFFF) && other != 0)
            iso = other;
    metadata.iso = checkedIso(iso);
    metadata.shutter_seconds = checkedShutter(exif.fExposureTime.As_real64());
    metadata.aperture = checkedAperture(exif.fFNumber.As_real64());
    metadata.focal_length = checkedFocalLength(exif.fFocalLength.As_real64());
}

model::PhotoInfo Dng::info()
{
    dng_negative & negative = readNegative();
    negative.SynchronizeMetadata();
    checkSensor(rawIfd(), negative);

    model::PhotoInfo info;
    info.sensor.size = sizeOf(rawIfd().Bounds());
    info.sensor.mosaic.data_format = sampleType(rawIfd());
    if (!isLinear(rawIfd()))
        info.sensor.mosaic.pattern = bayerPattern(negative.GetMosaicInfo());
    info.sensor.linearization = readLevels(negative.GetLinearizationInfo(), info.sensor.size);
    if (isLinear(rawIfd()))
        info.sensor = linearSensor(info.sensor.linearization.active_area);
    info.own_profiles = readProfiles(rawIfd(), negative);
    if (negative.HasCameraNeutral())
    {
        const dng_vector & neutral = negative.CameraNeutral();
        info.as_shot_neutral = Eigen::Vector3f(float(neutral[0]), float(neutral[1]), float(neutral[2]));
    }
    else if (negative.HasCameraWhiteXY())
    {
        const dng_xy_coord & white = negative.CameraWhiteXY();
        color::UserCameraProfile as_shot;
        as_shot.updateCameraProfile(info.own_profiles.front(), Eigen::Vector2f(float(white.x), float(white.y)));
        info.as_shot_neutral = as_shot.camera_white;
    }
    if (negative.HasNoiseProfile())
    {
        const dng_noise_profile & profile = negative.NoiseProfile();
        model::SensorNoise noise;
        for (uint32 i = 0; i < profile.NumFunctions(); ++i)
        {
            noise.scale += float(profile.NoiseFunction(i).Scale() / profile.NumFunctions());
            noise.offset += float(profile.NoiseFunction(i).Offset() / profile.NumFunctions());
        }
        if (noise.scale > 0.0f && noise.offset >= 0.0f && std::isfinite(noise.scale) && std::isfinite(noise.offset))
        {
            if (noise.offset == 0.0f)
                noise.offset = NOISE_OF_BLACK * noise.scale;
            info.noise = noise;
        }
    }
    const color::Rect2i & area = info.sensor.linearization.active_area;
    DngCorrections corrections = readCorrections(m_host, m_stream, rawIfd(), negative, info.sensor.mosaic.pattern, {area.w, area.h});
    info.lens = std::move(corrections.lens);
    info.gains = std::move(corrections.gains);
    info.not_applied = std::move(corrections.not_applied);
    info.gain = float(negative.Stage3Gain());
    info.gain_table = readGainTable(negative, info.own_profiles.front().total_baseline_exposure - std::log2(info.gain));
    info.shadow_scale = float(negative.ShadowScale());
    if (negative.HasBaseOrientation() && negative.BaseOrientation().IsValid())
        info.orientation = color::Orientation(negative.BaseOrientation().GetTIFF());
    if (const dng_exif * exif = negative.GetExif())
    {
        info.metadata.make = text(exif->fMake);
        info.metadata.model = text(exif->fModel);
        info.metadata.lens = text(exif->fLensName);
        readCapture(*exif, info.metadata);
    }
    return info;
}

std::vector<std::byte> Dng::samples()
{
    dng_negative & negative = readNegative();
    checkSensor(rawIfd(), negative);
    const uint32 planes = rawIfd().fSamplesPerPixel;
    uint32 pixel_type = rawIfd().PixelType();
    negative.ReadStage1Image(m_host, m_stream, m_info);
    const dng_image * image = negative.Stage1Image();
    if (!image || image->Planes() != planes || image->PixelType() != pixel_type || image->Bounds() != rawIfd().Bounds())
        corrupt("the raw image does not match its description");
    if (isLinear(rawIfd()))
    {
        readLevels(negative.GetLinearizationInfo(), sizeOf(image->Bounds()));
        negative.ReadOpcodeLists(m_host, m_stream, m_info);
        negative.BuildStage2Image(m_host);
        image = negative.Stage2Image();
        pixel_type = ttShort;
        if (!image || image->Planes() != planes || image->PixelType() != pixel_type)
            corrupt("the raw image does not match its description");
    }

    const model::Size size = sizeOf(image->Bounds());
    std::vector<std::byte> samples(size_t(size.width) * size_t(size.height) * planes * TagTypeSize(pixel_type));
    dng_pixel_buffer buffer(image->Bounds(), 0, planes, pixel_type, pcInterleaved, samples.data());
    image->Get(buffer);
    return samples;
}

model::Image Dng::preview(int32_t preferred_width)
{
    std::vector<dng_ifd *> previews;
    std::vector<int32_t> widths;
    for (uint32 i = 0; i < m_info.IFDCount(); ++i)
    {
        dng_ifd * ifd = m_info.fIFD[i];
        if (!ifd || !ifd->fPreviewInfo.fIsPrimary || ifd->Bounds().IsEmpty())
            continue;
        previews.push_back(ifd);
        widths.push_back(int32_t(ifd->Bounds().W()));
    }
    const auto chosen = choosePreview(widths, preferred_width);
    if (!chosen)
        throw Failure(model::ErrorCode::NotFound, "the file has no preview");
    dng_ifd & ifd = *previews[*chosen];
    if (ifd.fSamplesPerPixel < 3 || ifd.PixelType() != ttByte)
        unsupported("this kind of preview is not supported");

    const std::unique_ptr<dng_image> pixels(m_host.Make_dng_image(ifd.Bounds(), ifd.fSamplesPerPixel, ifd.PixelType()));
    ifd.ReadImage(m_host, m_stream, *pixels);
    model::Image image;
    image.size = sizeOf(ifd.Bounds());
    image.format = model::OutputFormat::Rgb8;
    image.pixels.resize(size_t(image.size.width) * size_t(image.size.height) * 3);
    dng_pixel_buffer buffer(ifd.Bounds(), 0, 3, ttByte, pcInterleaved, image.pixels.data());
    pixels->Get(buffer);
    return image;
}
}

model::PhotoInfo dngInfo(const model::FileReader & file)
{
    return withSdkErrors([&] { return Dng(file).info(); });
}

std::vector<std::byte> dngSamples(const model::FileReader & file)
{
    return withSdkErrors([&] { return Dng(file).samples(); });
}

model::Image dngPreview(const model::FileReader & file, int32_t preferred_width)
{
    return withSdkErrors([&] { return Dng(file).preview(preferred_width); });
}

model::StoredThumbnail dngThumbnail(const model::FileReader & file, int32_t preferred_width)
{
    return withSdkErrors([&] {
        Dng dng(file);
        const color::Orientation orientation = dng.info().orientation;
        return model::StoredThumbnail{dng.preview(preferred_width), orientation};
    });
}
}
