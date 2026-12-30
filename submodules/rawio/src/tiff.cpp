#include "tiff.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <future>
#include <thread>
#include <utility>
#include <vector>
#include <zlib.h>
#include "exif.h"
#include "failure.h"
#include <file_writer.h>
#include "icc_profile.h"

namespace rawio
{
namespace
{
static_assert(std::endian::native == std::endian::little);

const int CHANNELS = 3;
const size_t STRIP_SIZE = 1 << 20; /// about, before the compression
const int COMPRESSION_LEVEL = 4;
const unsigned MAX_THREADS = 8;
const double DOTS_PER_INCH = 300.0;

struct Strips
{
    int32_t rows;
    std::vector<uint32_t> offsets;
    std::vector<uint32_t> sizes;
};

Bytes compressStrip(std::span<const std::byte> pixels, size_t row_size)
{
    std::vector<uint16_t> differences(pixels.size() / sizeof(uint16_t));
    const size_t row_values = row_size / sizeof(uint16_t);
    std::memcpy(differences.data(), pixels.data(), pixels.size());
    for (size_t row = 0; row < differences.size(); row += row_values)
        for (size_t i = row + row_values - 1; i >= row + CHANNELS; --i)
            differences[i] = uint16_t(differences[i] - differences[i - CHANNELS]);
    uLongf size = compressBound(uLong(pixels.size()));
    Bytes result(size);
    if (compress2(result.data(), &size, reinterpret_cast<const Bytef *>(differences.data()), uLong(pixels.size()),
        COMPRESSION_LEVEL) != Z_OK)
        throw std::bad_alloc();
    result.resize(size);
    return result;
}

Bytes makeHeader(const model::Image & image, const model::TiffOptions & options, const Strips & strips)
{
    const uint32_t bits[CHANNELS] = {16, 16, 16};
    const uint32_t deflate = 8, rgb = 2, one_plane = 1, inch = 2, differences = 2;
    const model::Metadata metadata = options.metadata.value_or(model::Metadata());
    Directory root;
    addCamera(root, metadata);
    root.number32(256, uint32_t(image.size.width));
    root.number32(257, uint32_t(image.size.height));
    root.numbers16(258, bits);
    root.number16(259, deflate);
    root.number16(262, rgb);
    root.numbers32(273, strips.offsets);
    root.number16(277, CHANNELS);
    root.number32(278, uint32_t(strips.rows));
    root.numbers32(279, strips.sizes);
    root.fraction(282, DOTS_PER_INCH);
    root.fraction(283, DOTS_PER_INCH);
    root.number16(284, one_plane);
    root.number16(296, inch);
    root.number16(317, differences);
    if (options.colours)
        root.data(34675, iccProfile(*options.colours));
    Bytes tiff = startTiff();
    if (options.metadata)
        appendWithExif(tiff, root, metadata, image.size, options.colours);
    else
        root.appendTo(tiff);
    return tiff;
}
}

void writeTiff(model::FileWriter & file, const model::Image & image, const model::TiffOptions & options)
{
    if (image.format != model::OutputFormat::Rgb16)
        throw Failure(model::ErrorCode::InvalidValue, "a TIFF needs an image with 16 bits per colour");
    const size_t row_size = size_t(std::max(image.size.width, 0)) * CHANNELS * sizeof(uint16_t);
    if (image.size.width <= 0 || image.size.height <= 0 || image.pixels.size() != row_size * size_t(image.size.height))
        throw Failure(model::ErrorCode::InvalidValue, "the image size does not match its pixels");

    const int32_t rows = int32_t(std::max<size_t>(STRIP_SIZE / row_size, 1));
    const size_t count = (size_t(image.size.height) + size_t(rows) - 1) / size_t(rows);
    Strips strips{rows, std::vector<uint32_t>(count), std::vector<uint32_t>(count)};
    const std::span<const std::byte> pixels(image.pixels);
    const size_t strip_size = row_size * size_t(rows);
    const size_t at_once = std::clamp(std::thread::hardware_concurrency() / 2, 1u, MAX_THREADS);

    const size_t header_size = makeHeader(image, options, strips).size();
    written(file.append(std::vector<std::byte>(header_size)));
    uint64_t end = header_size;
    for (size_t first = 0; first < count; first += at_once)
    {
        std::vector<std::future<Bytes>> compressed;
        for (size_t i = first; i < std::min(first + at_once, count); ++i)
            compressed.push_back(std::async(std::launch::async, compressStrip,
                pixels.subspan(i * strip_size, std::min(strip_size, pixels.size() - i * strip_size)), row_size));
        for (size_t i = 0; i < compressed.size(); ++i)
        {
            Bytes strip = compressed[i].get();
            strips.offsets[first + i] = uint32_t(end);
            strips.sizes[first + i] = uint32_t(strip.size());
            strip.resize(strip.size() + strip.size() % 2);
            end += strip.size();
            if (end > UINT32_MAX)
                throw Failure(model::ErrorCode::InvalidValue, "the image is too large for a TIFF");
            written(file.append(std::as_bytes(std::span(strip))));
        }
    }
    const Bytes header = makeHeader(image, options, strips);
    written(file.rewriteStart(std::as_bytes(std::span(header))));
}
}
