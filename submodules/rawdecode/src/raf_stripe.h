#pragma once

#include "raf_layout.h"

#include <cstddef>

namespace rawdecode::raf
{

struct Stripe
{
    std::span<const uint8_t> data;
    std::span<const uint8_t> steps; /// one for each band, or empty when nothing was lost
    int bits = 0;
    int bands = 0;
    int columns = 0; /// that are inside of the picture
};

/// Throws Error when the data is damaged.
void decodeStripe(const Stripe & stripe, const Layout & layout, uint16_t * out, size_t row_length);

}
