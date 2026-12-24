#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <vector>
#include "model/error.h"
#include "model/image.h"
#include "model/metadata.h"

namespace model
{
struct JpegOptions
{
    int quality = 99; /// 1 to 100
    bool srgb_profile = false; /// embeds a profile that says the image is sRGB
    /// Written as EXIF, without the picture style. The orientation is always 1, so the image has to be upright.
    std::optional<Metadata> metadata;

    bool operator==(const JpegOptions &) const = default;
};

/// 16 bits per colour, compressed without loss.
struct TiffOptions
{
    bool srgb_profile = false; /// the same as for a JPEG
    std::optional<Metadata> metadata;

    bool operator==(const TiffOptions &) const = default;
};

enum class ExistingFile
{
    Keep, /// writing fails with AlreadyExists
    Replace
};

/// Calls block, so they belong on a worker, and can come from several workers at once.
class ImageWriter
{
public:
    virtual ~ImageWriter() = default;

    /// Only for images with 8 bits per colour.
    virtual Result<std::vector<std::byte>> encodeJpeg(const Image & image, const JpegOptions & options) = 0;
    /// A failure or a crash never leaves a part of the image under the given name.
    virtual Result<void> writeJpeg(const Image & image, const std::filesystem::path & file, const JpegOptions & options,
        ExistingFile existing = ExistingFile::Keep) = 0;
    /// Only for images with 16 bits per colour.
    virtual Result<void> writeTiff(const Image & image, const std::filesystem::path & file, const TiffOptions & options,
        ExistingFile existing = ExistingFile::Keep) = 0;
};
}
