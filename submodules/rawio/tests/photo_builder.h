#pragma once

#include <array>
#include <functional>
#include <random>
#include <rawio/jpeg_files.h>
#include "tiff_builder.h"

/// Small synthetic raw files. They hold only what the decoders need, and no part of a real photo.

const int RAW_WIDTH = 64;
const int RAW_HEIGHT = 48;

inline std::vector<uint16_t> testSamples(int minimum = 600, int range = 3000)
{
    std::vector<uint16_t> samples;
    for (int y = 0; y < RAW_HEIGHT; ++y)
        for (int x = 0; x < RAW_WIDTH; ++x)
            samples.push_back(uint16_t(minimum + (x * 31 + y * 17 + (x ^ y) % 5) % range));
    return samples;
}

inline model::Image testImage(int width, int height, model::OutputFormat format = model::OutputFormat::Rgb8)
{
    model::Image image{{width, height}, format, {}};
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            for (int value : {x * 255 / width, y * 255 / height, 128})
                image.pixels.push_back(std::byte(value));
            if (format == model::OutputFormat::Rgba8)
                image.pixels.push_back(std::byte(77));
        }
    return image;
}

inline Bytes testJpeg(int width, int height)
{
    const auto jpeg = rawio::JpegFiles(toDisk()).encodeJpeg(testImage(width, height), {90}).value();
    const uint8_t * data = reinterpret_cast<const uint8_t *>(jpeg.data());
    return Bytes(data, data + jpeg.size());
}

class BitWriter
{
public:
    explicit BitWriter(bool stuff_jpeg) : m_stuff_jpeg(stuff_jpeg) {}

    void write(uint32_t value, int count)
    {
        for (int i = count - 1; i >= 0; --i)
        {
            m_byte = uint8_t(m_byte << 1 | (value >> i & 1));
            if (++m_count == 8)
                flushByte();
        }
    }
    Bytes finish()
    {
        while (m_count)
            write(1, 1);
        return std::move(m_data);
    }
private:
    void flushByte()
    {
        m_data.push_back(m_byte);
        if (m_stuff_jpeg && m_byte == 0xFF)
            m_data.push_back(0);
        m_byte = 0;
        m_count = 0;
    }

    bool m_stuff_jpeg;
    Bytes m_data;
    uint8_t m_byte = 0;
    int m_count = 0;
};

/// Every length category has a code of 5 bits. The first predictor is used.
inline Bytes losslessJpeg(const std::vector<uint16_t> & samples, int width, int height, int components)
{
    const auto put16be = [](Bytes & out, int value) {
        out.push_back(uint8_t(value >> 8));
        out.push_back(uint8_t(value));
    };
    Bytes jpeg = {0xFF, 0xD8, 0xFF, 0xC4};
    put16be(jpeg, 2 + 17 + 17);
    jpeg.push_back(0);
    for (int length = 1; length <= 16; ++length)
        jpeg.push_back(length == 5 ? 17 : 0);
    for (int symbol = 0; symbol <= 16; ++symbol)
        jpeg.push_back(uint8_t(symbol));
    jpeg.insert(jpeg.end(), {0xFF, 0xC3});
    put16be(jpeg, 8 + components * 3);
    jpeg.push_back(14);
    put16be(jpeg, height);
    put16be(jpeg, width);
    jpeg.push_back(uint8_t(components));
    for (int c = 0; c < components; ++c)
        jpeg.insert(jpeg.end(), {uint8_t(c + 1), 0x11, 0});
    jpeg.insert(jpeg.end(), {0xFF, 0xDA});
    put16be(jpeg, 6 + components * 2);
    jpeg.push_back(uint8_t(components));
    for (int c = 0; c < components; ++c)
        jpeg.insert(jpeg.end(), {uint8_t(c + 1), 0});
    jpeg.insert(jpeg.end(), {1, 0, 0});

    BitWriter bits(true);
    const int count = width * components;
    for (int i = 0; i < count * height; ++i)
    {
        const int x = i % count;
        const int prediction = x >= components ? samples[i - components] : i >= count ? samples[i - count] : 1 << 13;
        const int difference = samples[i] - prediction;
        int category = 0;
        while (std::abs(difference) >> category)
            ++category;
        bits.write(uint32_t(category), 5);
        bits.write(uint32_t(difference < 0 ? difference + (1 << category) - 1 : difference), category);
    }
    const Bytes data = bits.finish();
    jpeg.insert(jpeg.end(), data.begin(), data.end());
    jpeg.insert(jpeg.end(), {0xFF, 0xD9});
    return jpeg;
}

inline void patchTag(Bytes & file, size_t directory, uint16_t tag, uint32_t value)
{
    size_t entry = directory + 2;
    while ((file[entry] | file[entry + 1] << 8) != tag)
        entry += 12;
    patch32(file, entry + 8, value);
}

inline void addCapture(Directory & exif)
{
    exif.text(0x9003, "2024:02:29 23:58:07").text(0x9011, "-03:30").shorts(0x8827, {6400}).fractions(0x829A, {0.004}, 5)
        .fractions(0x829D, {5.6}, 5).fractions(0x920A, {18.0}, 5);
}

using ChangeTags = std::function<void(Directory &)>;

struct Cr2Changes
{
    ChangeTags raw = [](Directory &) {};
    ChangeTags notes = [](Directory &) {};
    ChangeTags exif = [](Directory &) {};
    std::string model = "Canon EOS 77D";
};

/// The sensor data is stored in two strips of 40 and 24 columns.
inline Bytes makeCr2(const std::vector<uint16_t> & samples, const Cr2Changes & changes = {})
{
    std::vector<uint16_t> strips;
    for (const auto [left, right] : {std::pair(0, 40), std::pair(40, RAW_WIDTH)})
        for (int y = 0; y < RAW_HEIGHT; ++y)
            for (int x = left; x < right; ++x)
                strips.push_back(samples[size_t(y) * RAW_WIDTH + x]);

    Bytes file = {'I', 'I', 42, 0, 0, 0, 0, 0, 'C', 'R', 2, 0, 0, 0, 0, 0};
    const Bytes sensor = losslessJpeg(strips, RAW_WIDTH / 2, RAW_HEIGHT, 2);
    const Bytes large = testJpeg(48, 32), small = testJpeg(24, 16);

    std::vector<uint32_t> colours(1602);
    const uint32_t as_shot[] = {2048, 1024, 1024, 1536};
    std::ranges::copy(as_shot, colours.begin() + 63);
    const uint32_t presets[] = {2100, 1024, 1024, 1500, 5200, 2300, 1024, 1024, 1300, 7000,
                                2200, 1024, 1024, 1400, 6000, 1500, 1024, 1024, 2400, 3200};
    std::ranges::copy(presets, colours.begin() + 133);
    for (int i = 0; i < 4; ++i)
        colours[326 + i] = 511 + i % 2;
    colours[783] = 14000;

    std::vector<uint32_t> processing(14);
    processing[10] = 0x84;
    Directory notes;
    notes.shorts(0x00A0, processing).shorts(0x4001, colours)
        .shorts(0x00E0, {0, uint32_t(RAW_WIDTH), uint32_t(RAW_HEIGHT), 0, 0, 5, 2, 60, 45});
    changes.notes(notes);
    const uint32_t notes_at = notes.appendTo(file);
    Directory exif;
    exif.text(0xA434, "EF-S18-55mm f/4-5.6");
    addCapture(exif);
    changes.exif(exif);
    exif.bytes(0x927C, Bytes(8), 7);
    const uint32_t exif_at = exif.appendTo(file);
    patchTag(file, exif_at, 0x927C, notes_at);

    Directory raw;
    raw.longs(0x0111, {append(file, sensor)}).longs(0x0117, {uint32_t(sensor.size())}).shorts(0xC640, {1, 40, 24});
    changes.raw(raw);
    Directory thumbnail;
    thumbnail.longs(0x0201, {append(file, small)}).longs(0x0202, {uint32_t(small.size())});
    const uint32_t thumbnail_at = thumbnail.appendTo(file);
    Directory root;
    root.text(0x010F, "Canon").text(0x0110, changes.model).shorts(0x0112, {6}).longs(0x8769, {exif_at})
        .longs(0x0111, {append(file, large)}).longs(0x0117, {uint32_t(large.size())});
    patch32(file, 4, root.appendTo(file, thumbnail_at));
    patch32(file, 12, raw.appendTo(file));
    return file;
}

/// The same function scrambles and unscrambles.
inline void scrambleSr2(Bytes & data, uint32_t key)
{
    std::array<uint32_t, 128> pad{};
    for (int i = 0; i < 4; ++i)
        pad[i] = key = key * 48828125u + 1u;
    pad[3] = pad[3] << 1 | (pad[0] ^ pad[2]) >> 31;
    for (int i = 4; i < 127; ++i)
        pad[i] = (pad[i - 4] ^ pad[i - 2]) << 1 | (pad[i - 3] ^ pad[i - 1]) >> 31;
    for (size_t i = 127, at = 0; at + 4 <= data.size(); ++i, at += 4)
    {
        const uint32_t word = pad[i & 127] = pad[(i + 1) & 127] ^ pad[(i + 65) & 127];
        for (int b = 0; b < 4; ++b)
            data[at + b] ^= uint8_t(word >> (24 - 8 * b));
    }
}

enum class ArwKind
{
    Uncompressed,
    Compressed,
    LosslessTiles
};

inline Bytes makeArw(const std::vector<uint16_t> & samples, ArwKind kind, const std::string & style = "Standard")
{
    Bytes file = {'I', 'I', 42, 0, 0, 0, 0, 0};
    const uint32_t width = RAW_WIDTH, height = RAW_HEIGHT;
    Directory raw;
    raw.longs(0x0100, {width}).longs(0x0101, {height}).bytes(0x828E, {0, 1, 1, 2})
        .longs(0xC61F, {3, 2}).longs(0xC620, {56, 40});
    if (kind == ArwKind::LosslessTiles)
    {
        std::vector<uint32_t> offsets, sizes;
        for (int top = 0; top < RAW_HEIGHT; top += 24)
            for (int left = 0; left < RAW_WIDTH; left += 32)
            {
                std::vector<uint16_t> cells;
                for (int y = top; y < top + 24; y += 2)
                    for (int x = left; x < left + 32; x += 2)
                        for (const auto [dx, dy] : {std::pair(0, 0), std::pair(1, 0), std::pair(0, 1), std::pair(1, 1)})
                            cells.push_back(samples[size_t(y + dy) * RAW_WIDTH + x + dx]);
                const Bytes tile = losslessJpeg(cells, 16, 12, 4);
                offsets.push_back(append(file, tile));
                sizes.push_back(uint32_t(tile.size()));
            }
        raw.shorts(0x0103, {7}).longs(0x0142, {32}).longs(0x0143, {24}).longs(0x0144, offsets).longs(0x0145, sizes);
    }
    else
    {
        Bytes data;
        if (kind == ArwKind::Uncompressed)
            for (uint16_t sample : samples)
                put16(data, sample);
        else
            for (size_t block = 0; block < samples.size() / 16; ++block)
            {
                const uint32_t level = 100 + uint32_t(block) % 1000;
                put32(data, level | level << 11 | 0u << 22 | 1u << 26);
                data.resize(data.size() + 12);
            }
        raw.shorts(0x0103, {kind == ArwKind::Uncompressed ? 1u : 32767u}).longs(0x0111, {append(file, data)})
            .longs(0x0117, {uint32_t(data.size())}).shorts(0x7010, {16380, 16380, 16380, 16380});
    }
    const uint32_t raw_at = raw.appendTo(file);

    Directory sr2;
    sr2.shorts(0x7310, {512, 512, 512, 512}).shorts(0x7313, {2200, 1024, 1024, 1700}).shorts(0x787F, {15360})
        .shorts(0x7800, {1400, uint32_t(-300), uint32_t(-76), uint32_t(-200), 1500, uint32_t(-276), 10, uint32_t(-500), 1514}, 8)
        .shorts(0x782C, {1500, 1024, 2500}).shorts(0x782B, {2400, 1024, 1500});
    const uint32_t sr2_at = append(file, {});
    Bytes sr2_data;
    // Positions inside the block count from the start of the file.
    sr2.appendTo(sr2_data, 0, uint32_t(-int64_t(sr2_at)));
    sr2_data.resize((sr2_data.size() + 3) & ~size_t(3));
    scrambleSr2(sr2_data, 12345);
    append(file, sr2_data);
    Directory priv;
    priv.longs(0x7200, {sr2_at}).longs(0x7201, {uint32_t(sr2_data.size())}).longs(0x7221, {12345});
    const uint32_t priv_at = priv.appendTo(file);

    Directory notes;
    notes.text(0xB020, style).longs(0xB025, {3}).longs(0x2004, {0}).longs(0x2005, {0}).shorts(0x200E, {0});
    Bytes header = {'S', 'O', 'N', 'Y', ' ', 'D', 'S', 'C', ' ', 0, 0, 0};
    const uint32_t notes_at = append(file, header);
    notes.appendTo(file);
    Directory exif;
    addCapture(exif);
    Directory names;
    names.text(1, "R03");
    const uint32_t names_at = names.appendTo(file);
    exif.text(0xA434, "FE 35mm F1.8").bytes(0x927C, Bytes(8), 7).shorts(0xA001, {65535}).longs(0xA005, {names_at});
    const uint32_t exif_at = exif.appendTo(file);
    patchTag(file, exif_at, 0x927C, notes_at);

    const Bytes preview = testJpeg(40, 30);
    Bytes priv_pointer;
    put32(priv_pointer, priv_at);
    Directory root;
    root.text(0x010F, "SONY").text(0x0110, "ILCE-7M3").shorts(0x0112, {8}).longs(0x014A, {raw_at})
        .longs(0x8769, {exif_at}).bytes(0xC634, priv_pointer)
        .longs(0x0201, {append(file, preview)}).longs(0x0202, {uint32_t(preview.size())});
    patch32(file, 4, root.appendTo(file));
    return file;
}

inline Bytes olympusStream(const std::vector<uint16_t> & samples)
{
    BitWriter bits(false);
    bits.write(0, 28);
    bits.write(0, 28);
    for (int y = 0; y < RAW_HEIGHT; ++y)
    {
        struct Context
        {
            int magnitude = 0, trend = 0, calm = 0;
        } contexts[2];
        const uint16_t * row = samples.data() + size_t(y) * RAW_WIDTH;
        const uint16_t * up = y >= 2 ? row - 2 * RAW_WIDTH : nullptr;
        for (int x = 0; x < RAW_WIDTH; ++x)
        {
            int prediction = 0;
            if (!up)
                prediction = x >= 2 ? row[x - 2] : 0;
            else if (x < 2)
                prediction = up[x];
            else
            {
                const int west = row[x - 2], north = up[x], corner = up[x - 2];
                const int dw = std::abs(west - corner), dn = std::abs(north - corner);
                if ((west < corner && corner < north) || (north < corner && corner < west))
                    prediction = dw > 32 || dn > 32 ? west + north - corner : (west + north) >> 1;
                else
                    prediction = dw > dn ? west : north;
            }
            Context & c = contexts[x & 1];
            const int extra = c.calm < 3 ? 2 : 0;
            int n = 2 + extra;
            while (c.magnitude >> (n + extra))
                ++n;
            const int difference = row[x] - prediction;
            const int coded = (difference >> 2) - c.trend;
            c.magnitude = coded < 0 ? ~coded : coded;
            bits.write(coded < 0, 1);
            bits.write(uint32_t(difference & 3), 2);
            const int high = c.magnitude >> n;
            if (high < 12)
                bits.write(1, high + 1);
            else
            {
                bits.write(0, 12);
                bits.write(uint32_t(high) << 1, 16 - n);
            }
            bits.write(uint32_t(c.magnitude) & ((1u << n) - 1), n);
            const int decoded = (difference >> 2);
            c.trend = (decoded * 3 + c.trend) >> 5;
            c.calm = c.magnitude > 16 ? 0 : c.calm + 1;
        }
    }
    Bytes stream = bits.finish();
    stream.resize(std::max<size_t>(stream.size(), RAW_WIDTH * RAW_HEIGHT * 7 / 8));
    return stream;
}

inline Bytes makeOrf(const std::vector<uint16_t> & samples, uint32_t picture_mode = 2)
{
    Bytes file = {'I', 'I', 'R', 'O', 0, 0, 0, 0};
    const Bytes stream = olympusStream(samples);
    const uint32_t stream_at = append(file, stream);
    const Bytes preview = testJpeg(40, 30);

    const uint32_t maker = append(file, Bytes{'O', 'L', 'Y', 'M', 'P', 'U', 'S', 0, 'I', 'I', 3, 0});
    file.resize(file.size() + 2 + 3 * 12 + 4);
    Directory processing;
    processing.shorts(0x0100, {500, 400}).shorts(0x0102, {330, 600}).shorts(0x010B, {520, 380})
        .shorts(0x0200, {400, uint32_t(-100), uint32_t(-44), uint32_t(-50), 380, uint32_t(-74), 5, uint32_t(-120), 371})
        .shorts(0x0600, {256, 256, 256, 256}).shorts(0x0612, {4}).shorts(0x0613, {2}).shorts(0x0614, {56}).shorts(0x0615, {42});
    const uint32_t processing_at = processing.appendTo(file, 0, maker) - maker;
    Directory settings;
    settings.longs(0x0101, {append(file, preview) - maker}).longs(0x0102, {uint32_t(preview.size())})
        .shorts(0x0503, {0, uint32_t(-5), 5}, 8).shorts(0x0505, {0, uint32_t(-5), 5}, 8).shorts(0x0507, {0})
        .shorts(0x050F, {0, uint32_t(-1), 1, 0}, 8).shorts(0x0520, {picture_mode, 2}).shorts(0x0529, {0, 0, 0, 0});
    const uint32_t settings_at = settings.appendTo(file, 0, maker) - maker;
    Directory equipment;
    equipment.text(0x0203, "M.ZUIKO 12-40mm F2.8");
    const uint32_t equipment_at = equipment.appendTo(file, 0, maker) - maker;
    Directory notes;
    notes.longs(0x2010, {equipment_at}).longs(0x2020, {settings_at}).longs(0x2040, {processing_at});
    Bytes notes_data;
    notes.appendTo(notes_data);
    std::ranges::copy(notes_data, file.begin() + maker + 12);

    Directory exif;
    addCapture(exif);
    exif.bytes(0x927C, Bytes(8), 7);
    const uint32_t exif_at = exif.appendTo(file);
    patchTag(file, exif_at, 0x927C, maker);
    Directory root;
    root.text(0x010F, "OLYMPUS CORPORATION").text(0x0110, "E-M1MarkII").shorts(0x0112, {1})
        .longs(0x0100, {uint32_t(RAW_WIDTH)}).longs(0x0101, {uint32_t(RAW_HEIGHT)})
        .longs(0x0111, {stream_at}).longs(0x0117, {uint32_t(stream.size())}).longs(0x8769, {exif_at});
    patch32(file, 4, root.appendTo(file));
    return file;
}

/// The raw image is in the first directory, a JPEG preview in the second.
enum class NefKind
{
    Compressed,
    Packed,
    Words
};

/// The lossless codes for 14 bits.
inline Bytes nikonStream(const std::vector<uint16_t> & samples, int start)
{
    const int counts[] = {0, 1, 4, 2, 2, 3, 1, 2};
    const int lengths[] = {7, 6, 8, 5, 9, 4, 10, 3, 11, 12, 2, 0, 1, 13, 14};
    std::array<std::pair<uint32_t, int>, 15> codes;
    uint32_t code = 0;
    size_t symbol = 0;
    for (int bits = 1; bits <= 8; ++bits, code <<= 1)
        for (int i = 0; i < counts[bits - 1]; ++i)
            codes[size_t(lengths[symbol++])] = {code++, bits};
    BitWriter bits(false);
    for (int i = 0; i < RAW_WIDTH * RAW_HEIGHT; ++i)
    {
        const int prediction = i % RAW_WIDTH >= 2 ? samples[i - 2] : i >= 2 * RAW_WIDTH ? samples[i - 2 * RAW_WIDTH] : start;
        const int difference = samples[i] - prediction;
        int length = 0;
        while (std::abs(difference) >> length)
            ++length;
        bits.write(codes[size_t(length)].first, codes[size_t(length)].second);
        bits.write(uint32_t(difference < 0 ? difference + (1 << length) - 1 : difference), length);
    }
    return bits.finish();
}

inline Bytes makeNef(const std::vector<uint16_t> & samples, NefKind kind, const std::string & model = "NIKON D750",
    int compression = 3)
{
    Bytes file = {'I', 'I', 42, 0, 0, 0, 0, 0};
    const int start = 2048;
    Bytes stream;
    if (kind == NefKind::Compressed)
        stream = nikonStream(samples, start);
    else if (kind == NefKind::Words)
        for (uint16_t sample : samples)
            put16(stream, sample);
    else
    {
        BitWriter bits(false);
        for (uint16_t sample : samples)
            bits.write(sample, 14);
        stream = bits.finish();
    }
    const uint32_t stream_at = append(file, stream);
    const Bytes preview = testJpeg(40, 30);
    const uint32_t preview_at = append(file, preview);

    Bytes table = {0x46, 0x30};
    for (int i = 0; i < 4; ++i)
        put16(table, start);
    table.resize(12);
    Bytes style(28);
    std::ranges::copy(std::string("0100VIVID"), style.begin());
    Bytes tiff = {'I', 'I', 42, 0, 0, 0, 0, 0};
    Directory notes;
    notes.fractions(0x000C, {2.0, 1.5, 1.0, 1.0}, 5).bytes(0x0023, style, 7).bytes(0x0025, {72, 1}, 7)
        .shorts(0x003D, {600, 600, 600, 600}).shorts(0x0045, {4, 2, 56, 42}).shorts(0x0093, {uint32_t(compression)})
        .fractions(0x0084, {18.0, 55.0, 3.5, 5.6}, 5).bytes(0x0096, table, 7).shorts(0x001E, {2}).shorts(0x0022, {65535});
    patch32(tiff, 4, notes.appendTo(tiff));
    Bytes maker = {'N', 'i', 'k', 'o', 'n', 0, 2, 0x10, 0, 0};
    maker.insert(maker.end(), tiff.begin(), tiff.end());

    Directory exif;
    addCapture(exif);
    exif.bytes(0x927C, maker, 7);
    const uint32_t exif_at = exif.appendTo(file);
    Directory small;
    small.longs(0x00FE, {1}).longs(0x0201, {preview_at}).longs(0x0202, {uint32_t(preview.size())});
    const uint32_t small_at = small.appendTo(file);
    Directory raw;
    raw.longs(0x00FE, {0}).longs(0x0100, {uint32_t(RAW_WIDTH)}).longs(0x0101, {uint32_t(RAW_HEIGHT)}).shorts(0x0102, {14})
        .shorts(0x0103, {kind == NefKind::Compressed ? 34713u : 1u}).longs(0x0111, {stream_at})
        .longs(0x0116, {uint32_t(RAW_HEIGHT)}).longs(0x0117, {uint32_t(stream.size())}).bytes(0x828E, {0, 1, 1, 2});
    const uint32_t raw_at = raw.appendTo(file);
    Directory root;
    root.text(0x010F, "NIKON CORPORATION").text(0x0110, model).shorts(0x0112, {8}).longs(0x014A, {small_at, raw_at})
        .longs(0x8769, {exif_at});
    patch32(file, 4, root.appendTo(file));
    return file;
}

/// The first directory has the raw image, the second a JPEG preview.
inline Bytes makePef(const std::vector<uint16_t> & samples, const std::string & model = "PENTAX K-5")
{
    const int code_bits = 4;
    BitWriter bits(false);
    for (int i = 0; i < RAW_WIDTH * RAW_HEIGHT; ++i)
    {
        const int prediction = i % RAW_WIDTH >= 2 ? samples[i - 2] : i >= 2 * RAW_WIDTH ? samples[i - 2 * RAW_WIDTH] : 0;
        const int difference = samples[i] - prediction;
        int length = 0;
        while (std::abs(difference) >> length)
            ++length;
        bits.write(uint32_t(length), code_bits);
        bits.write(uint32_t(difference < 0 ? difference + (1 << length) - 1 : difference), length);
    }
    Bytes file = {'I', 'I', 42, 0, 0, 0, 0, 0};
    const Bytes stream = bits.finish();
    const uint32_t stream_at = append(file, stream);
    const Bytes preview = testJpeg(40, 30);
    const uint32_t preview_at = append(file, preview);

    Bytes codes = {3, 0};
    codes.resize(14);
    for (uint32_t length = 0; length < 15; ++length)
        put16(codes, length << (12 - code_bits));
    codes.insert(codes.end(), 15, uint8_t(code_bits));
    Bytes balances = {2, 0};
    for (const uint32_t value : {53190u - 2850u, 0u, 10000u, 20000u, 53190u - 6250u, 0u, 18000u, 11000u})
        put16(balances, value);
    Directory notes;
    notes.shorts(0x0038, {4, 2}).shorts(0x0039, {56, 42}).shorts(0x0037, {1}).shorts(0x004F, {1}).bytes(0x0069, {0, 2, 0, 0}, 7).bytes(0x0079, {0, 0}).shorts(0x0200, {600, 600, 600, 600})
        .shorts(0x0201, {16384, 8192, 8192, 12288}).bytes(0x0220, codes, 7).bytes(0x0221, balances, 7);
    const uint32_t maker = append(file, Bytes{'A', 'O', 'C', 0, 'I', 'I'});
    notes.appendTo(file);

    Directory exif;
    addCapture(exif);
    exif.bytes(0x927C, Bytes(8), 7).bytes(0xA302, {2, 0, 2, 0, 2, 1, 1, 0}, 7);
    const uint32_t exif_at = exif.appendTo(file);
    patchTag(file, exif_at, 0x927C, maker);
    Directory second;
    second.longs(0x0201, {preview_at}).longs(0x0202, {uint32_t(preview.size())});
    const uint32_t second_at = second.appendTo(file);
    Directory root;
    root.text(0x010F, "PENTAX").text(0x0110, model).shorts(0x0112, {1})
        .longs(0x0100, {uint32_t(RAW_WIDTH)}).longs(0x0101, {uint32_t(RAW_HEIGHT)}).shorts(0x0102, {14}).shorts(0x0103, {65535})
        .longs(0x0111, {stream_at}).longs(0x0117, {uint32_t(stream.size())}).longs(0x8769, {exif_at});
    patch32(file, 4, root.appendTo(file, second_at));
    return file;
}

inline void put16Big(Bytes & out, uint32_t value) { out.insert(out.end(), {uint8_t(value >> 8), uint8_t(value)}); }
inline void put32Big(Bytes & out, uint32_t value) { put16Big(out, value >> 16); put16Big(out, value & 0xFFFF); }

/// A JPEG with these directories as its EXIF.
inline Bytes wrapJpeg(const Bytes & tiff)
{
    const Bytes picture = testJpeg(40, 30);
    Bytes jpeg = {0xFF, 0xD8, 0xFF, 0xE1};
    put16Big(jpeg, uint32_t(tiff.size() + 8));
    jpeg.insert(jpeg.end(), {'E', 'x', 'i', 'f', 0, 0});
    jpeg.insert(jpeg.end(), tiff.begin(), tiff.end());
    jpeg.insert(jpeg.end(), picture.begin() + 2, picture.end());
    return jpeg;
}

/// Bayer, or the pattern of X-Trans.
inline Bytes wrapRaf(const Bytes & samples, model::Size size, bool is_xtrans)
{
    Bytes tiff = {'I', 'I', 42, 0, 0, 0, 0, 0};
    Directory exif;
    addCapture(exif);
    const uint32_t exif_at = exif.text(0xA434, "XF35mmF2 R WR").appendTo(tiff);
    Directory root;
    root.text(0x010F, "FUJIFILM").text(0x0110, "X-A5").shorts(0x0112, {6}).longs(0x8769, {exif_at});
    patch32(tiff, 4, root.appendTo(tiff));
    Bytes jpeg = wrapJpeg(tiff);

    Bytes records;
    const auto addWords = [&](uint32_t tag, uint32_t first, uint32_t second) {
        for (const uint32_t value : {tag, 4u, first, second})
            put16Big(records, value);
    };
    put32Big(records, is_xtrans ? 5 : 4);
    addWords(0x0110, 2, 3);
    addWords(0x0111, uint32_t(size.height - 6), uint32_t(size.width - 8));
    addWords(0x9650, uint32_t(-172) & 0xFFFF, 100);
    addWords(0x0130, is_xtrans ? 0x0C0C : 0x0A0B, is_xtrans ? 0x0C0C : 0x0908);
    if (is_xtrans)
    {
        put32Big(records, 0x01310024);
        records.insert(records.end(), {1, 0, 2, 1, 2, 0, 2, 1, 1, 0, 1, 1, 0, 1, 1, 2, 1, 1,
                                       1, 2, 0, 1, 0, 2, 0, 1, 1, 2, 1, 1, 2, 1, 1, 0, 1, 1});
    }

    Bytes sensor = {'I', 'I', 42, 0, 8, 0, 0, 0};
    Directory outer;
    const uint32_t tags_at = 8 + 2 + 12 + 4;
    outer.longs(0xF000, {tags_at}).appendTo(sensor);
    Directory tags;
    const uint32_t samples_at = 512;
    tags.longs(0xF001, {uint32_t(size.width)}).longs(0xF002, {uint32_t(size.height)}).longs(0xF003, {14})
        .longs(0xF007, {samples_at}).longs(0xF008, {uint32_t(samples.size())})
        .longs(0xF00A, std::vector<uint32_t>(is_xtrans ? 36 : 4, 600))
        .longs(0xF00C, {200, 260, 600, 17, 200, 400, 300, 21}).longs(0xF00E, {200, 400, 300}).appendTo(sensor);
    sensor.resize(samples_at);
    sensor.insert(sensor.end(), samples.begin(), samples.end());

    const std::string start = "FUJIFILMCCD-RAW 0201FF129301X-A5";
    Bytes file(start.begin(), start.end());
    file.resize(84);
    uint32_t at = 148;
    for (const Bytes * part : {&jpeg, &records, &sensor})
    {
        put32Big(file, at);
        put32Big(file, uint32_t(part->size()));
        at += uint32_t(part->size());
    }
    file.resize(148);
    for (const Bytes * part : {&jpeg, &records, &sensor})
        file.insert(file.end(), part->begin(), part->end());
    return file;
}

inline Bytes makeRaf(const std::vector<uint16_t> & samples, bool is_xtrans = false)
{
    Bytes words;
    for (const uint16_t sample : samples)
        put16(words, sample);
    return wrapRaf(words, {RAW_WIDTH, RAW_HEIGHT}, is_xtrans);
}

const model::Size COMPRESSED_RAF_SIZE{792, 36};

/// Random bits are a valid picture. With more ones than zeros no number is too large.
inline Bytes makeCompressedRaf(bool is_lossy, bool is_xtrans)
{
    const uint32_t stripes = 2, bands = 6, stripe_size = 40960;
    Bytes data = {'I', 'S', uint8_t(!is_lossy), uint8_t(is_xtrans ? 16 : 0), 14};
    for (const uint32_t value : {uint32_t(COMPRESSED_RAF_SIZE.height), stripes * 768, uint32_t(COMPRESSED_RAF_SIZE.width), 768u})
        put16Big(data, value);
    data.push_back(uint8_t(stripes));
    put16Big(data, bands);
    for (uint32_t i = 0; i < stripes; ++i)
        put32Big(data, stripe_size);
    data.resize(32);
    if (is_lossy)
        for (const uint8_t step : {0, 1, 1, 3, 9, 40, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 5, 5, 0, 255, 2, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0})
            data.push_back(step);
    std::mt19937 random(20261224);
    for (uint32_t i = 0; i < stripes * stripe_size; ++i)
    {
        const uint32_t bits = uint32_t(random());
        data.push_back(uint8_t(bits | bits >> 8));
    }
    return wrapRaf(data, COMPRESSED_RAF_SIZE, is_xtrans);
}

const model::Size RW2_SIZE{140, 120};

/// They fill two sections, the second only in part. With few ones no number is too large.
inline Bytes rw2Samples(bool has_few_ones = true)
{
    Bytes samples(0x8000);
    std::mt19937 random(20261224);
    for (uint8_t & byte : samples)
        byte = uint8_t(has_few_ones ? random() & random() & random() : random());
    return samples;
}

/// Two stripes with the codes of cameras with 12 bits, for which all bits are valid.
inline void addStripes(Directory & root, uint32_t samples_at, uint32_t size)
{
    const auto list = [](const std::vector<uint32_t> & values, bool is_long, size_t entries) {
        Bytes data;
        put16(data, uint32_t(entries));
        for (const uint32_t value : values)
            is_long ? put32(data, value) : put16(data, value);
        return data;
    };
    const std::string codes[] = {"11110", "11100", "1100", "100", "010", "00", "011", "101", "1101", "11101", "111110", "1111110", "1111111",
        "11111110", "11111111", "111111111110", "111111111111"};
    std::vector<uint32_t> table;
    for (const std::string & code : codes)
        table.insert(table.end(), {uint32_t(code.size()), uint32_t(std::stoul(code, nullptr, 2))});
    const uint32_t first_width = 64, half = size / 2, height = uint32_t(RW2_SIZE.height);
    root.bytes(0x0039, list(std::vector<uint32_t>(6, 65536), true, 6), 7).bytes(0x003A, list(std::vector<uint32_t>(6, 0), true, 6), 7)
        .shorts(0x003B, {4095}).shorts(0x003C, {1000}).shorts(0x003D, {2000}).shorts(0x003E, {2000}).shorts(0x003F, {3000})
        .bytes(0x0040, list(table, false, 17), 7).bytes(0x0041, list(std::vector<uint32_t>(17, 0), false, 17), 7).shorts(0x0042, {2}).shorts(0x0043, {1})
        .bytes(0x0044, list({samples_at, samples_at + half}, true, 2), 7).bytes(0x0045, list({0, first_width}, true, 2), 7)
        .bytes(0x0046, list({half * 8, half * 8}, true, 2), 7).bytes(0x0047, list({first_width, uint32_t(RW2_SIZE.width) - first_width}, false, 2), 7)
        .bytes(0x0048, list({height, height}, false, 2), 7);
}

inline Bytes makeRw2(const Bytes & samples, uint32_t raw_format = 4)
{
    Bytes tiff = {'I', 'I', 42, 0, 0, 0, 0, 0};
    const uint32_t maker = append(tiff, Bytes{'P', 'a', 'n', 'a', 's', 'o', 'n', 'i', 'c', 0, 0, 0});
    Directory notes;
    notes.text(0x0051, "LUMIX G 20/F1.7").shorts(0x0039, {65535}).shorts(0x0040, {0}).shorts(0x0079, {0}).shorts(0x0089, {2}).appendTo(tiff);
    Directory exif;
    addCapture(exif);
    const uint32_t exif_at = exif.bytes(0x927C, Bytes(8), 7).shorts(0xA001, {1}).appendTo(tiff);
    patchTag(tiff, exif_at, 0x927C, maker);
    Directory ifd0;
    patch32(tiff, 4, ifd0.longs(0x8769, {exif_at}).appendTo(tiff));

    Bytes balances;
    for (const uint32_t value : {2, 9, 512, 256, 384, 24, 320, 256, 640})
        put16(balances, value);
    Bytes distortion;
    for (const uint32_t value : {0, 0, 549, 0, 5197, 0, 358, 1, 6359, 69, 508, 65536 - 4958, 82, 569, 0, 0})
        put16(distortion, value);
    Bytes file = {'I', 'I', 'U', 0, 0, 0, 0, 0};
    const uint32_t samples_at = append(file, samples);
    Directory root;
    root.shorts(0x0002, {uint32_t(RW2_SIZE.width)}).shorts(0x0003, {uint32_t(RW2_SIZE.height)})
        .shorts(0x0004, {4}).shorts(0x0005, {8}).shorts(0x0006, {116}).shorts(0x0007, {128})
        .shorts(0x0009, {4}).shorts(0x000A, {12}).shorts(0x000E, {4095}).shorts(0x000F, {4095}).shorts(0x0010, {4095})
        .shorts(0x001C, {128}).shorts(0x001D, {129}).shorts(0x001E, {130}).shorts(0x0024, {512}).shorts(0x0025, {256}).shorts(0x0026, {384})
        .bytes(0x0027, balances, 7).shorts(0x002D, {raw_format}).bytes(0x002E, wrapJpeg(tiff), 7)
        .shorts(0x002F, {6}).shorts(0x0030, {10}).shorts(0x0031, {114}).shorts(0x0032, {124})
        .text(0x010F, "Panasonic").text(0x0110, "DMC-G3").shorts(0x0112, {8}).longs(0x0118, {samples_at})
        .bytes(0x0119, distortion, 7);
    if (raw_format == 8)
        addStripes(root, samples_at, uint32_t(samples.size()));
    patch32(file, 4, root.appendTo(file));
    return file;
}

inline Bytes makeDng(const std::vector<uint16_t> & samples, const ChangeTags & change = [](Directory &) {}, int bits = 16)
{
    Bytes file = {'I', 'I', 42, 0, 0, 0, 0, 0};
    Bytes data;
    for (uint16_t sample : samples)
        if (bits == 16)
            put16(data, sample);
        else
            data.push_back(uint8_t(sample));
    const Bytes preview = testJpeg(40, 30);
    Directory preview_tags;
    preview_tags.longs(0x00FE, {1}).longs(0x0100, {40}).longs(0x0101, {30}).shorts(0x0102, {8, 8, 8}).shorts(0x0103, {7})
        .shorts(0x0106, {6}).longs(0x0111, {append(file, preview)}).shorts(0x0115, {3}).longs(0x0116, {30})
        .longs(0x0117, {uint32_t(preview.size())}).shorts(0x011C, {1}).shorts(0x0212, {1, 1});
    const uint32_t preview_at = preview_tags.appendTo(file);

    Directory exif;
    exif.text(0xA434, "Test 50mm");
    addCapture(exif);
    const uint32_t exif_at = exif.appendTo(file);
    Directory root;
    root.longs(0x00FE, {0}).longs(0x0100, {uint32_t(RAW_WIDTH)}).longs(0x0101, {uint32_t(RAW_HEIGHT)})
        .shorts(0x0102, {uint32_t(bits)}).shorts(0x0103, {1}).shorts(0x0106, {32803}).text(0x010F, "Maker")
        .text(0x0110, "Camera One").longs(0x0111, {append(file, data)}).shorts(0x0112, {3}).shorts(0x0115, {1})
        .longs(0x0116, {uint32_t(RAW_HEIGHT)}).longs(0x0117, {uint32_t(data.size())}).shorts(0x011C, {1})
        .longs(0x014A, {preview_at}).shorts(0x828D, {2, 2}).bytes(0x828E, {0, 1, 1, 2}).longs(0x8769, {exif_at})
        .bytes(0xC612, {1, 4, 0, 0}).bytes(0xC613, {1, 4, 0, 0}).text(0xC614, "Maker Camera One")
        .bytes(0xC616, {0, 1, 2}).shorts(0xC617, {1})
        .longs(0xC61A, {256}).longs(0xC61D, {bits == 16 ? 15000u : 255u})
        .longs(0xC61F, {0, 0}).longs(0xC620, {60, 44}).longs(0xC68D, {2, 4, 46, 64})
        .fractions(0xC621, {0.8, -0.2, -0.05, -0.3, 1.1, 0.2, -0.05, 0.2, 0.6})
        .fractions(0xC628, {0.5, 1.0, 0.6}, 5).shorts(0xC65A, {21});
    change(root);
    patch32(file, 4, root.appendTo(file));
    return file;
}
