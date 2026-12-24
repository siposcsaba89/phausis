#pragma once

#include <array>
#include <cstdint>
#include <span>

/// How samples are sorted into lines, see docs/formats/raf-compressed.md.
namespace rawdecode::raf
{

const int STRIPE_WIDTH = 768;
const int BAND_HEIGHT = 6;
const int BLOCK = 6; /// columns after which the colour filter and the places repeat
const int LINES = 12;

enum Line : uint8_t
{
    R1, R2, R3,
    G1, G2, G3, G4, G5, G6,
    B1, B2, B3
};

const std::array<int, 4> FIRST_LINE{R1, G1, B1, LINES}; /// of each colour

struct Layout
{
    int cfa_size;
    std::array<uint8_t, 36> cfa;
    int line_length;
    std::array<uint8_t, BLOCK> place; /// of each column of a block
    /// Bit 0 for the even places 0, 4, 8, ..., bit 1 for 2, 6, 10, ... They are no pixels and have no code.
    std::array<uint8_t, LINES> without_code;

    int placesOfBlock() const { return line_length * BLOCK / STRIPE_WIDTH; }
};

const Layout & bayerLayout();
const Layout & xtransLayout();

/// Writes the first columns of a band into the picture. Their number is a multiple of BLOCK.
void storeBand(const Layout & layout, const std::array<const uint16_t *, LINES> & lines, int columns, uint16_t * out, size_t row_length);

}
