#pragma once

#include <span>
#include <model/image_writer.h>

namespace rawio
{
/// Colour is stored in full resolution (4:4:4).
class JpegFiles : public model::ImageWriter
{
public:
    model::Result<std::vector<std::byte>> encodeJpeg(const model::Image & image,
        const model::JpegOptions & options) override;
    model::Result<void> writeJpeg(const model::Image & image, const std::filesystem::path & file,
        const model::JpegOptions & options, model::ExistingFile existing = model::ExistingFile::Keep) override;
    model::Result<model::Image> decodeJpeg(std::span<const std::byte> jpeg) const;
};
}
