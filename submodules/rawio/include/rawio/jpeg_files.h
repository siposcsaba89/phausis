#pragma once

#include <span>
#include <model/file_writer.h>
#include <model/image_writer.h>

namespace rawio
{
/// Writes JPEG files, with the colour in full resolution (4:4:4), and TIFF files.
class JpegFiles : public model::ImageWriter
{
public:
    explicit JpegFiles(model::SaveFile save);

    model::Result<std::vector<std::byte>> encodeJpeg(const model::Image & image,
        const model::JpegOptions & options) override;
    model::Result<void> writeJpeg(const model::Image & image, const std::filesystem::path & file,
        const model::JpegOptions & options, model::ExistingFile existing = model::ExistingFile::Keep) override;
    model::Result<void> writeTiff(const model::Image & image, const std::filesystem::path & file,
        const model::TiffOptions & options, model::ExistingFile existing = model::ExistingFile::Keep) override;
    model::Result<model::Image> decodeJpeg(std::span<const std::byte> jpeg) const;
private:
    model::SaveFile m_save;
};
}
