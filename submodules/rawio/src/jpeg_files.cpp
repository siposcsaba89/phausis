#include "rawio/jpeg_files.h"

#include "failure.h"
#include "file_writer.h"
#include "jpeg.h"
#include "tiff.h"

namespace rawio
{
model::Result<std::vector<std::byte>> JpegFiles::encodeJpeg(const model::Image & image, const model::JpegOptions & options)
{
    return guarded({}, [&] { return rawio::encodeJpeg(image, options); });
}

model::Result<void> JpegFiles::writeJpeg(const model::Image & image, const std::filesystem::path & file,
    const model::JpegOptions & options, model::ExistingFile existing)
{
    return guarded(file, [&] {
        std::error_code error;
        if (existing == model::ExistingFile::Keep && std::filesystem::exists(file, error))
            throwAlreadyExists();
        writeFile(file, rawio::encodeJpeg(image, options), existing);
    });
}

model::Result<void> JpegFiles::writeTiff(const model::Image & image, const std::filesystem::path & file,
    const model::TiffOptions & options, model::ExistingFile existing)
{
    return guarded(file, [&] {
        std::error_code error;
        if (existing == model::ExistingFile::Keep && std::filesystem::exists(file, error))
            throwAlreadyExists();
        NewFile output(file);
        rawio::writeTiff(output, image, options);
        output.finish(existing);
    });
}

model::Result<model::Image> JpegFiles::decodeJpeg(std::span<const std::byte> jpeg) const
{
    return guarded({}, [&] {
        return rawio::decodeJpeg({reinterpret_cast<const uint8_t *>(jpeg.data()), jpeg.size()});
    });
}
}
