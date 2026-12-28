#include <clip_levels.h>
#include "formats.h"

#include <algorithm>
#include <new>
#include <utility>

namespace rawdecode
{

namespace
{
const int32_t MAX_SIDE = 1 << 16;

bool isStartOfFrame(uint8_t marker)
{
    return marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC;
}

void checkPattern(const Info & info)
{
    const auto sites = std::span(info.cfa).first(info.cfa_size == 6 ? 36 : 4);
    const auto count = [&](uint8_t colour) { return std::ranges::count(sites, colour); };
    const std::array counts{count(0), count(1), count(2)};
    const bool is_bayer = info.cfa_size == 2 && counts == std::array<ptrdiff_t, 3>{1, 2, 1};
    const bool is_xtrans = info.cfa_size == 6 && counts == std::array<ptrdiff_t, 3>{8, 20, 8};
    if (!is_bayer && !is_xtrans)
        throw Error(Status::Unsupported, "not an RGB Bayer or X-Trans sensor");
}
}

const char * toString(Status status)
{
    switch (status)
    {
    case Status::Ok: return "ok";
    case Status::OpenFailed: return "cannot open file";
    case Status::NotRecognised: return "not a recognised raw file";
    case Status::Unsupported: return "unsupported raw variant";
    case Status::Corrupt: return "corrupt raw file";
    case Status::ReadFailed: return "cannot read file";
    case Status::OutOfMemory: return "out of memory";
    }
    return "unknown";
}

void setBayerPattern(Info & info, const std::array<uint8_t, 4> & pattern)
{
    info.cfa_size = 2;
    std::ranges::copy(pattern, info.cfa.begin());
}

void setBayerBlack(Info & info, const std::array<float, 4> & black)
{
    for (size_t i = 0; i < 4; ++i)
    {
        const bool is_row_of_red = info.cfa[i] == 0 || info.cfa[i ^ 1] == 0;
        info.black[i] = info.cfa[i] == 0 ? black[0] : info.cfa[i] == 2 ? black[3] : is_row_of_red ? black[1] : black[2];
    }
}

bool readBayerPattern(Info & info, const Ifd & exif)
{
    const uint16_t pattern = 0xA302;
    if (!exif.has(pattern))
        return false;
    const std::vector<uint8_t> v = exif.bytes(pattern, 8);
    setBayerPattern(info, {v[4], v[5], v[6], v[7]});
    return true;
}

void checkGeometry(const Info & info)
{
    if (info.width < 32 || info.height < 32 || info.width > MAX_SIDE || info.height > MAX_SIDE)
        throw Error(Status::Corrupt, "invalid image size");
    const Rect & c = info.crop;
    if (c.x < 0 || c.y < 0 || c.width < 2 || c.height < 2 ||
        c.width > info.width - c.x || c.height > info.height - c.y)
        throw Error(Status::Corrupt, "invalid crop");
    checkPattern(info);
    for (float b : info.black)
        if (!(b >= 0.0f && b < info.white))
            throw Error(Status::Corrupt, "invalid black or white level");
}

void setWhiteBalance(Info & info, double r, double g, double b)
{
    if (r <= 0 || g <= 0 || b <= 0)
        throw Error(Status::Corrupt, "invalid white balance");
    info.wb_gain = {{float(r / g), 1.0f, float(b / g)}};
}

void addPreset(Info & info, float temperature, double r, double g, double b)
{
    if (r <= 0 || g <= 0 || b <= 0)
        return;
    WhiteBalancePreset p;
    p.temperature = temperature;
    p.gain = {{float(r / g), 1.0f, float(b / g)}};
    info.wb_presets.push_back(p);
}

void setMakerMatrix(Info & info, const std::vector<int64_t> & m)
{
    std::array<float, 9> out;
    for (int r = 0; r < 3; ++r)
    {
        const double sum = double(m[r * 3] + m[r * 3 + 1] + m[r * 3 + 2]);
        if (sum <= 0)
            return;
        for (int c = 0; c < 3; ++c)
            out[r * 3 + c] = float(m[r * 3 + c] / sum);
    }
    info.maker_matrix = out;
    info.has_maker_matrix = true;
}

void readCapture(Info & info, const Ifd & exif)
{
    const auto fraction = [&](uint16_t tag) {
        return optionalTag([&]() { return std::optional<double>(exif.fraction(tag)); });
    };
    for (const auto & [time, offset] : {std::pair<uint16_t, uint16_t>{0x9003, 0x9011}, {0x9004, 0x9012}})
    {
        if (!info.capture_time.empty())
            break;
        info.capture_time = optionalTag([&]() { return exif.text(time); });
        info.utc_offset = optionalTag([&]() { return exif.text(offset); });
    }
    /// The first tag has 16 bits. Above that the value is in one of the others.
    for (const uint16_t tag : {0x8827, 0x8832, 0x8831, 0x8833})
    {
        if (info.iso && *info.iso != UINT16_MAX)
            break;
        if (const auto iso = optionalTag([&]() { return std::optional<int64_t>(exif.value(tag)); }))
            info.iso = iso;
    }
    info.shutter_seconds = fraction(0x829A);
    info.aperture = fraction(0x829D);
    info.focal_length = fraction(0x920A);
}

void addPreview(Info & info, Reader & reader, uint64_t offset, uint64_t size)
{
    if (size < 4 || size > UINT32_MAX || offset > reader.size() || size > reader.size() - offset)
        return;
    const uint64_t end = offset + size;
    const std::vector<uint8_t> soi = reader.read(offset, 2);
    if (soi[0] != 0xFF || soi[1] != 0xD8)
        return;
    for (uint64_t p = offset + 2; p + 9 <= end;)
    {
        const std::vector<uint8_t> h = reader.read(p, 9);
        if (h[0] != 0xFF)
            return;
        if (isStartOfFrame(h[1]))
        {
            Preview preview;
            preview.offset = offset;
            preview.size = uint32_t(size);
            preview.height = h[5] << 8 | h[6];
            preview.width = h[7] << 8 | h[8];
            if (preview.width && preview.height)
                info.previews.push_back(preview);
            return;
        }
        p += h[1] == 0xFF ? 1 : 2 + (h[2] << 8 | h[3]);
    }
}

std::string extensions()
{
    std::string all;
    for (const FormatType & type : formatTypes())
        all.append(all.empty() ? "" : " ").append(type.extensions);
    return all;
}

struct RawFile::Impl
{
    std::unique_ptr<Reader> reader;
    std::unique_ptr<Format> format;
    Info info;
    std::string message;

    template <class F>
    Status guard(F f)
    {
        message.clear();
        try
        {
            f();
            return Status::Ok;
        }
        catch (const Error & e)
        {
            message = e.what();
            return e.status();
        }
        catch (const std::bad_alloc &)
        {
            message = "out of memory";
            return Status::OutOfMemory;
        }
    }
};

RawFile::RawFile() : m_impl(new Impl()) {}
RawFile::~RawFile() = default;
RawFile::RawFile(RawFile &&) noexcept = default;
RawFile & RawFile::operator=(RawFile &&) noexcept = default;

Status RawFile::open(std::unique_ptr<Source> source)
{
    m_impl.reset(new Impl());
    Impl & d = *m_impl;
    const Status status = d.guard([&]() {
        d.reader.reset(new SourceReader(std::move(source)));
        if (d.reader->size() >= 8)
        {
            for (const FormatType & type : formatTypes())
                if (!d.format)
                    d.format = type.open(*d.reader, d.info);
        }
        if (!d.format)
            throw Error(Status::NotRecognised, toString(Status::NotRecognised));
        d.info.white = clippedWhite(d.info.model, d.info.white);
        std::stable_sort(d.info.wb_presets.begin(), d.info.wb_presets.end(),
            [](const WhiteBalancePreset & a, const WhiteBalancePreset & b) { return a.temperature < b.temperature; });
    });
    if (status != Status::Ok)
    {
        d.format.reset();
        d.reader.reset();
        d.info = Info();
    }
    return status;
}

const Info & RawFile::info() const
{
    return m_impl->info;
}

Status RawFile::decode(uint16_t * mosaic)
{
    Impl & d = *m_impl;
    return d.guard([&]() {
        if (!d.format || !mosaic)
            throw Error(Status::OpenFailed, "no file is open");
        d.format->decode(*d.reader, mosaic);
    });
}

Status RawFile::decode(std::vector<uint16_t> & mosaic)
{
    Impl & d = *m_impl;
    const Status status = d.guard([&]() { mosaic.resize(size_t(d.info.width) * size_t(d.info.height)); });
    return status == Status::Ok ? decode(mosaic.data()) : status;
}

Status RawFile::readPreview(const Preview & preview, std::vector<uint8_t> & jpeg)
{
    Impl & d = *m_impl;
    return d.guard([&]() {
        if (!d.reader)
            throw Error(Status::OpenFailed, "no file is open");
        jpeg = d.reader->read(preview.offset, preview.size);
    });
}

const std::string & RawFile::message() const
{
    return m_impl->message;
}

}
