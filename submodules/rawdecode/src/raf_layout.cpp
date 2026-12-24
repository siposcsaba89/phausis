#include "raf_layout.h"

namespace rawdecode::raf
{

const Layout & bayerLayout()
{
    static const Layout layout{2, {0, 1, 1, 2}, 384, {0, 0, 1, 1, 2, 2}, {}};
    return layout;
}

const Layout & xtransLayout()
{
    static const Layout layout{
        6,
        {1, 1, 0, 1, 1, 2,
         1, 1, 2, 1, 1, 0,
         2, 0, 1, 0, 2, 1,
         1, 1, 2, 1, 1, 0,
         1, 1, 0, 1, 1, 2,
         0, 2, 1, 2, 0, 1},
        512,
        {0, 1, 1, 2, 3, 3},
        {3, 1, 2,
         0, 0, 3, 0, 0, 3,
         3, 2, 1}};
    return layout;
}

void storeBand(const Layout & layout, const std::array<const uint16_t *, LINES> & lines, int columns, uint16_t * out, size_t row_length)
{
    const int places = layout.placesOfBlock();
    for (int row = 0; row < BAND_HEIGHT; ++row, out += row_length)
    {
        std::array<const uint16_t *, BLOCK> from;
        for (int x = 0; x < BLOCK; ++x)
        {
            const int colour = layout.cfa[size_t(row % layout.cfa_size * layout.cfa_size + x % layout.cfa_size)];
            const int line = colour == 1 ? row : row / 2;
            from[size_t(x)] = lines[size_t(FIRST_LINE[size_t(colour)] + line)] + layout.place[size_t(x)];
        }
        for (int x = 0, at = 0; x < columns; x += BLOCK, at += places)
            for (int i = 0; i < BLOCK; ++i)
                out[x + i] = from[size_t(i)][at];
    }
}

}
