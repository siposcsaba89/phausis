#include "raf_compressed.h"
#include "parallel.h"
#include "raf_stripe.h"
#include "reader.h"

namespace rawdecode::raf
{

namespace
{
const size_t MOST_THREADS = 16;
const size_t TABLE_UNIT = 16;

size_t paddedSize(size_t size) { return (size + TABLE_UNIT - 1) / TABLE_UNIT * TABLE_UNIT; }

const Layout & layoutOf(const Compression & compression)
{
    return compression.is_xtrans ? xtransLayout() : bayerLayout();
}

size_t stripesOffset(const Compression & compression)
{
    const size_t steps = compression.is_lossy ? size_t(compression.stripes) * paddedSize(size_t(compression.bands)) : 0;
    return COMPRESSION_HEADER_SIZE + paddedSize(size_t(compression.stripes) * 4) + steps;
}

/// Each code has at least one bit.
size_t leastStripeSize(const Compression & compression)
{
    return size_t(compression.bands) * BAND_HEIGHT * STRIPE_WIDTH / 8;
}

std::vector<Stripe> findStripes(const Compression & compression, std::span<const uint8_t> data)
{
    const size_t sizes_at = COMPRESSION_HEADER_SIZE;
    const size_t steps_at = sizes_at + paddedSize(size_t(compression.stripes) * 4);
    size_t at = stripesOffset(compression);
    std::vector<Stripe> stripes(size_t(compression.stripes));
    for (size_t i = 0; i < stripes.size(); ++i)
    {
        const size_t size = u32(&data[sizes_at + i * 4], ByteOrder::Big);
        if (size < leastStripeSize(compression) || size > data.size() - at)
            throw Error(Status::Corrupt, "invalid size of a stripe in a compressed RAF");
        Stripe & stripe = stripes[i];
        stripe.data = data.subspan(at, size);
        if (compression.is_lossy)
            stripe.steps = data.subspan(steps_at + i * paddedSize(size_t(compression.bands)), size_t(compression.bands));
        stripe.bits = compression.bits;
        stripe.bands = compression.bands;
        stripe.columns = std::min(STRIPE_WIDTH, compression.width - int(i) * STRIPE_WIDTH);
        at += size;
    }
    return stripes;
}
}

std::optional<Compression> readCompression(std::span<const uint8_t> start)
{
    if (start.size() < COMPRESSION_HEADER_SIZE)
        return {};
    const auto word = [&](size_t at) { return int32_t(u16(&start[at], ByteOrder::Big)); };
    const int signature = 0x4953, xtrans = 16;
    const Compression found{start[2] == 0, start[3] == xtrans, start[4], word(9), word(5), start[13], word(14)};
    const int32_t rounded_width = word(7);
    const bool is_valid = word(0) == signature && start[2] <= 1 && (start[3] == 0 || start[3] == xtrans) &&
        (found.bits == 12 || found.bits == 14 || found.bits == 16) &&
        found.height >= BAND_HEIGHT && found.height <= 16386 && found.height % BAND_HEIGHT == 0 && found.bands == found.height / BAND_HEIGHT &&
        found.width >= STRIPE_WIDTH && found.width <= 12288 && found.width % 24 == 0 && word(11) == STRIPE_WIDTH &&
        found.stripes >= 1 && found.stripes <= 16 && rounded_width == found.stripes * STRIPE_WIDTH &&
        rounded_width >= found.width && rounded_width - found.width < STRIPE_WIDTH;
    return is_valid ? std::optional(found) : std::nullopt;
}

void checkCompression(const Compression & compression, const Info & info, int bits, uint64_t size)
{
    if (compression.width != info.width || compression.height != info.height || compression.bits != bits)
        throw Error(Status::Corrupt, "the two headers of a compressed RAF are different");
    if (compression.bits == 12)
        throw Error(Status::Unsupported, "compressed RAF files with 12 bits are not supported");
    const Layout & layout = layoutOf(compression);
    if (info.cfa_size != layout.cfa_size || !std::equal(info.cfa.begin(), info.cfa.begin() + layout.cfa_size * layout.cfa_size, layout.cfa.begin()))
        throw Error(Status::Unsupported, "compressed RAF files with this colour filter are not supported");
    if (size < stripesOffset(compression) + uint64_t(compression.stripes) * leastStripeSize(compression))
        throw Error(Status::Corrupt, "too few samples in a compressed RAF");
}

void decodeCompressed(const Compression & compression, std::span<const uint8_t> data, uint16_t * mosaic)
{
    const std::vector<Stripe> stripes = findStripes(compression, data);
    forEachInParallel(stripes.size(), MOST_THREADS, [&](size_t i) {
        decodeStripe(stripes[i], layoutOf(compression), mosaic + i * STRIPE_WIDTH, size_t(compression.width));
    });
}

}
