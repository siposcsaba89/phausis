#include "rawio/jpeg_files.h"

#include <utility>
#include "failure.h"
#include "file_writer.h"
#include "jpeg.h"
#include "tiff.h"

namespace rawio
{
JpegFiles::JpegFiles(model::SaveFile save) : m_save(std::move(save))
{
}

model::Result<std::vector<std::byte>> JpegFiles::encodeJpeg(const model::Image & image, const model::JpegOptions & options)
{
    return guarded({}, [&] { return rawio::encodeJpeg(image, options); });
}

model::Result<void> JpegFiles::writeJpeg(const model::Image & image, const std::filesystem::path & file,
    const model::JpegOptions & options, model::ExistingFile existing)
{
    return guarded(file, [&] {
        writeFile(m_save, file, rawio::encodeJpeg(image, options), existing);
    });
}

model::Result<void> JpegFiles::writeTiff(const model::Image & image, const std::filesystem::path & file,
    const model::TiffOptions & options, model::ExistingFile existing)
{
    return guarded(file, [&] {
        const auto output = written(m_save(file, existing));
        rawio::writeTiff(*output, image, options);
        written(output->finish());
    });
}

model::Result<model::Image> JpegFiles::decodeJpeg(std::span<const std::byte> jpeg) const
{
    return guarded({}, [&] {
        return rawio::decodeJpeg({reinterpret_cast<const uint8_t *>(jpeg.data()), jpeg.size()});
    });
}
}
