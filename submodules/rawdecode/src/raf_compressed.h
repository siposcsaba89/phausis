#pragma once

#include "rawdecode/rawdecode.h"

#include <span>

namespace rawdecode::raf
{

const size_t COMPRESSION_HEADER_SIZE = 16;

/// The header of compressed samples.
struct Compression
{
    bool is_lossy = false;
    bool is_xtrans = false;
    int bits = 0;
    int32_t width = 0;
    int32_t height = 0;
    int stripes = 0;
    int bands = 0;
};

/// Nothing when these are other samples or the header is damaged.
std::optional<Compression> readCompression(std::span<const uint8_t> start);
/// Throws Error for kinds that cannot be read, and when the header does not fit to the file.
void checkCompression(const Compression & compression, const Info & info, int bits, uint64_t size);
/// The compression must be checked.
void decodeCompressed(const Compression & compression, std::span<const uint8_t> data, uint16_t * mosaic);

}
