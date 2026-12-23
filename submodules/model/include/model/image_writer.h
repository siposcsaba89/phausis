#pragma once

#include <cstddef>
#include <filesystem>
#include <vector>
#include "model/error.h"
#include "model/image.h"

namespace model
{
struct JpegOptions
{
    int quality = 99; /// 1 to 100

    bool operator==(const JpegOptions &) const = default;
};

enum class ExistingFile
{
    Keep, /// writing fails with AlreadyExists
    Replace
};

/// Takes 8-bit images. Calls block, so they belong on a worker, and can come from several workers at once.
class ImageWriter
{
public:
    virtual ~ImageWriter() = default;

    virtual Result<std::vector<std::byte>> encodeJpeg(const Image & image, const JpegOptions & options) = 0;
    /// A failure or a crash never leaves a part of the image under the given name.
    virtual Result<void> writeJpeg(const Image & image, const std::filesystem::path & file, const JpegOptions & options,
        ExistingFile existing = ExistingFile::Keep) = 0;
};
}
