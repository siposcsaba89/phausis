#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace rawdecode
{

enum class Status
{
    Ok = 0,
    OpenFailed = 1,
    NotRecognised = 2,
    Unsupported = 3,
    Corrupt = 4,
    ReadFailed = 5,
    OutOfMemory = 6,
};

const char * toString(Status status);

/// Of all files that can be read, such as ".orf .cr2".
std::string extensions();

struct Rect
{
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = 0;
    int32_t height = 0;
};

struct WhiteBalancePreset
{
    float temperature;
    std::array<float, 3> gain;
};

struct Preview
{
    uint64_t offset = 0;
    uint32_t size = 0;
    int32_t width = 0;
    int32_t height = 0;
};

/// A place at the distance r from the middle of the crop belongs at scale * (r + a r^3 + b r^5 + c r^7) in a straight picture.
struct LensDistortion
{
    double unit; /// the distance 1, in pixels
    double scale;
    std::array<double, 3> terms; /// a, b and c
};

enum class ColourSpace
{
    Srgb,
    AdobeRgb
};

struct Info
{
    std::string make;
    std::string model;
    std::string lens; /// empty when unknown
    std::string picture_style; /// empty when unknown
    /// The camera changed brightness, contrast or saturation beyond the picture style. This and the next two are empty when unknown.
    std::optional<bool> tone_adjusted;
    std::optional<bool> has_creative_filter;
    std::optional<ColourSpace> preview_colour_space;
    std::string capture_time; /// "2020:12:31 23:59:59" when valid, not checked
    std::string utc_offset; /// "+01:00" when valid, not checked
    std::optional<int64_t> iso; /// this and the next three are not checked either
    std::optional<double> shutter_seconds;
    std::optional<double> aperture;
    std::optional<double> focal_length;
    int32_t width = 0;
    int32_t height = 0;
    int32_t orientation = 1; /// EXIF orientation
    Rect crop;
    int32_t cfa_size = 2; /// 2 for Bayer, 6 for X-Trans
    std::array<uint8_t, 36> cfa{{0, 1, 1, 2}}; /// 0 red, 1 green, 2 blue; row-major cfa_size x cfa_size from the mosaic origin
    std::array<float, 36> black{}; /// of the place with the same index in cfa
    float white = 0.0f; /// of the file, or where the camera is known to clip when that is lower
    float baseline_exposure = 0.0f; /// in stops, by which the camera wants the photo to be brighter
    std::array<float, 3> wb_gain{{1, 1, 1}}; /// as shot, green = 1
    bool approximate_colours = false; /// the matrix is a guess, or fitted to pictures of the camera
    bool has_maker_matrix = false;
    std::array<float, 9> maker_matrix{{1, 0, 0, 0, 1, 0, 0, 0, 1}}; /// white-balanced camera RGB to linear sRGB, row-major
    /// XYZ in daylight (D65) to camera RGB, row-major. The presets tell more about the light, but Nikon stores none in most files.
    std::optional<std::array<float, 9>> xyz_to_camera;
    std::vector<WhiteBalancePreset> wb_presets; /// ascending temperature
    std::optional<LensDistortion> distortion; /// if the file tells it. Not checked
    std::vector<Preview> previews; /// embedded JPEGs
};

/// The bytes of a file. They are only read by the thread that calls RawFile.
class Source
{
public:
    virtual ~Source() = default;
    virtual uint64_t size() const = 0;
    /// Only asks for bytes before size(). False when not all of them could be read.
    virtual bool read(uint64_t offset, std::span<uint8_t> out) = 0;
};

class RawFile
{
public:
    RawFile();
    ~RawFile();
    RawFile(RawFile && other) noexcept;
    RawFile & operator=(RawFile && other) noexcept;

    /// Reads metadata only. Without a source the result is OpenFailed.
    Status open(std::unique_ptr<Source> source);
    const Info & info() const;

    /// Writes info().width * info().height values.
    Status decode(uint16_t * mosaic);
    Status decode(std::vector<uint16_t> & mosaic);

    Status readPreview(const Preview & preview, std::vector<uint8_t> & jpeg);

    /// Details of the last failure.
    const std::string & message() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

}
