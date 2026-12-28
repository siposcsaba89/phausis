#pragma once

#include <cstddef>
#include <span>
#include <vector>
#include <color/sensor.h>

namespace color
{
/// The mean becomes the black level, and the offsets are what each place is above it.
void setBlack(LinearizationInfo & levels, BlackOffsets black);
float largestOffset(const BlackOffsets & offsets);
bool areUsable(const LinearizationInfo & levels);

/// The raw value at which the sensor clips. Files often tell a white level below it, and what is between them is as good as
/// the rest. Some cameras clip below the white level. The white level, when the photo does not show anything else.
float clipLevel(const MosaicInfo & mosaic, const LinearizationInfo & levels, std::span<const std::byte> samples, int32_t samples_per_row);

/// For samples without their black offsets.
struct EvenLevels
{
    float black = 0.0f;
    float white = 0.0f; /// clipped samples of every channel reach it
    float highest = 0.0f; /// larger values are cut
};

EvenLevels evenLevels(const LinearizationInfo & levels, float clip_level);

/// Raw samples on the processor, with the same levels as in the kernels.
class SampleReader
{
public:
    /// The samples must stay as long as the reader.
    SampleReader(const MosaicInfo & mosaic, const LinearizationInfo & levels, std::span<const std::byte> samples, int32_t samples_per_row);
    /// A part of a row, from black as 0 to white as 1. The place counts from the corner of the active area.
    void read(int32_t x, int32_t y, std::span<float> values) const;
private:
    template <typename Sample>
    void look(int32_t x, int32_t y, std::span<float> values) const;

    SampleType m_type;
    std::span<const std::byte> m_samples;
    int32_t m_samples_per_row;
    Rect2i m_area;
    BlackOffsets m_offsets; /// as shares, too
    bool m_has_offsets;
    float m_highest;
    std::vector<float> m_table;
};
}
