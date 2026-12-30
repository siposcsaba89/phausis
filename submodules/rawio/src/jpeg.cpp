#include "jpeg.h"

#include <memory>
#include <type_traits>
#include <turbojpeg.h>
#include "exif.h"
#include "failure.h"
#include "icc_profile.h"

namespace rawio
{
namespace
{
const int64_t MAX_PIXELS = int64_t(1) << 28;
/// Damaged and hostile files must not take minutes or all the memory.
const int MAX_SCANS = 500;
const int MAX_MEGABYTES = 1024;

struct Destroy
{
    void operator()(tjhandle handle) const { tj3Destroy(handle); }
};
using Handle = std::unique_ptr<std::remove_pointer_t<tjhandle>, Destroy>;

struct Free
{
    void operator()(unsigned char * data) const { tj3Free(data); }
};

Handle makeHandle(int type)
{
    Handle handle(tj3Init(type));
    if (!handle)
        throw std::bad_alloc();
    return handle;
}

int pixelFormat(model::OutputFormat format)
{
    switch (format)
    {
    case model::OutputFormat::Rgb8: return TJPF_RGB;
    case model::OutputFormat::Rgba8: return TJPF_RGBX;
    default: throw Failure(model::ErrorCode::InvalidValue, "a JPEG needs an image with 8 bits per colour");
    }
}

/// Adobe stores the inks inverted, and other programs follow it. In place, because the image can be large.
void inksToRgb(std::vector<std::byte> & pixels)
{
    const size_t count = pixels.size() / 4;
    for (size_t i = 0; i < count; ++i)
        for (size_t c = 0, black = size_t(pixels[i * 4 + 3]); c < 3; ++c)
            pixels[i * 3 + c] = std::byte((size_t(pixels[i * 4 + c]) * black + 127) / 255);
    pixels.resize(count * 3);
}
}

model::Image decodeJpeg(std::span<const uint8_t> jpeg, int32_t preferred_width, std::vector<uint8_t> * profile)
{
    const Handle handle = makeHandle(TJINIT_DECOMPRESS);
    const auto check = [&](int result) {
        if (result != 0 && tj3GetErrorCode(handle.get()) != TJERR_WARNING)
            throw Failure(model::ErrorCode::Corrupt, std::string("the preview is damaged: ") + tj3GetErrorStr(handle.get()));
    };
    tj3Set(handle.get(), TJPARAM_SCANLIMIT, MAX_SCANS);
    tj3Set(handle.get(), TJPARAM_MAXMEMORY, MAX_MEGABYTES);
    check(tj3DecompressHeader(handle.get(), jpeg.data(), jpeg.size()));
    if (profile)
    {
        unsigned char * data = nullptr;
        size_t size = 0;
        tj3GetICCProfile(handle.get(), &data, &size);
        const std::unique_ptr<unsigned char, Free> owner(data);
        profile->assign(data, data + (data ? size : 0));
    }
    model::Image image;
    image.size = {tj3Get(handle.get(), TJPARAM_JPEGWIDTH), tj3Get(handle.get(), TJPARAM_JPEGHEIGHT)};
    if (image.size.width <= 0 || image.size.height <= 0 || int64_t(image.size.width) * image.size.height > MAX_PIXELS)
        throw Failure(model::ErrorCode::Corrupt, "the preview has an invalid size");
    tjscalingfactor scale{1, 1};
    while (preferred_width > 0 && scale.denom < 8 && TJSCALED(image.size.width, (tjscalingfactor{1, scale.denom * 2})) >
        preferred_width)
        scale.denom *= 2;
    check(tj3SetScalingFactor(handle.get(), scale));
    image.size = {TJSCALED(image.size.width, scale), TJSCALED(image.size.height, scale)};
    image.format = model::OutputFormat::Rgb8;
    const int colours = tj3Get(handle.get(), TJPARAM_COLORSPACE);
    const int format = colours == TJCS_CMYK || colours == TJCS_YCCK ? TJPF_CMYK : TJPF_RGB;
    image.pixels.resize(size_t(image.size.width) * image.size.height * tjPixelSize[format]);
    check(tj3Decompress8(handle.get(), jpeg.data(), jpeg.size(), reinterpret_cast<unsigned char *>(image.pixels.data()), 0,
        format));
    if (format == TJPF_CMYK)
        inksToRgb(image.pixels);
    return image;
}

std::vector<std::byte> encodeJpeg(const model::Image & image, const model::JpegOptions & options)
{
    const int format = pixelFormat(image.format);
    if (options.quality < 1 || options.quality > 100)
        throw Failure(model::ErrorCode::InvalidValue, "the JPEG quality must be from 1 to 100");
    if (image.size.width <= 0 || image.size.height <= 0 ||
        image.pixels.size() != size_t(image.size.width) * image.size.height * tjPixelSize[format])
        throw Failure(model::ErrorCode::InvalidValue, "the image size does not match its pixels");

    const Handle handle = makeHandle(TJINIT_COMPRESS);
    std::vector<uint8_t> profile = options.colours ? iccProfile(*options.colours) : std::vector<uint8_t>();
    unsigned char * data = nullptr;
    size_t size = 0;
    const bool ok = tj3Set(handle.get(), TJPARAM_QUALITY, options.quality) == 0 &&
        tj3Set(handle.get(), TJPARAM_SUBSAMP, TJSAMP_444) == 0 &&
        (profile.empty() || tj3SetICCProfile(handle.get(), profile.data(), profile.size()) == 0) &&
        tj3Compress8(handle.get(), reinterpret_cast<const unsigned char *>(image.pixels.data()), image.size.width, 0,
            image.size.height, format, &data, &size) == 0;
    const std::unique_ptr<unsigned char, Free> owner(data);
    if (!ok)
        throw Failure(model::ErrorCode::InvalidValue, std::string("cannot create the JPEG: ") + tj3GetErrorStr(handle.get()));
    const std::byte * bytes = reinterpret_cast<const std::byte *>(data);
    std::vector<std::byte> result(bytes, bytes + size);
    if (options.metadata)
        insertExif(result, *options.metadata, image.size, options.colours);
    return result;
}
}
