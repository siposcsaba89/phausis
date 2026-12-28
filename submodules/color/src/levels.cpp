#include <color/levels.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <numeric>
#include <optional>

namespace color
{
namespace
{
constexpr int32_t ROW_STEP = 8;
constexpr int64_t FEWEST_PIXELS = 8; /// fewer ones can be hot pixels
constexpr int64_t PIXELS_FOR_EACH_HOT_ONE = 1000000;
constexpr float SMALLEST_SHARE = 1e-4f; /// of all pixels
constexpr int64_t PEAK = 2; /// this many times more pixels than in a range below it that is 5 times as wide
constexpr float PEAK_WIDTH = 0.998f;

float takeMean(std::vector<float> & values)
{
    if (values.empty())
        return 0.0f;
    const float mean = float(std::accumulate(values.begin(), values.end(), 0.0) / double(values.size()));
    for (float & value : values)
        value -= mean;
    return mean;
}

float largest(const std::vector<float> & values)
{
    return values.empty() ? 0.0f : *std::ranges::max_element(values);
}

/// How many samples of each place of the mosaic have at least this value, for each value. X-Trans has one entry for each colour.
std::vector<std::vector<int64_t>> countFromAbove(const MosaicInfo & mosaic, const Rect2i & area, std::span<const std::byte> samples,
    int32_t samples_per_row)
{
    const bool is_xtrans = mosaic.pattern == MosaicInfo::PATTERN_XTRANS;
    const int32_t period = is_xtrans ? 6 : 2;
    const uint16_t * values = reinterpret_cast<const uint16_t *>(samples.data());
    std::vector<std::vector<int64_t>> from(is_xtrans ? 3 : 4, std::vector<int64_t>(65537));
    for (int32_t y = 0; y < area.h; ++y)
    {
        if (y % ROW_STEP > 1)
            continue;
        const uint16_t * row = values + size_t(area.y + y) * samples_per_row + area.x;
        for (int32_t first = 0; first < period; ++first)
        {
            const int32_t place = y % period * period + first;
            std::vector<int64_t> & counts = from[is_xtrans ? mosaic.xtrans[size_t(place)] : size_t(place)];
            for (int32_t x = first; x < area.w; x += period)
                ++counts[row[x]];
        }
    }
    for (std::vector<int64_t> & counts : from)
        for (size_t i = counts.size() - 1; i-- > 0;)
            counts[i] += counts[i + 1];
    return from;
}

int64_t fewOf(const std::vector<int64_t> & from)
{
    return std::max(FEWEST_PIXELS, from[0] / PIXELS_FOR_EACH_HOT_ONE);
}

int32_t highestOf(const std::vector<int64_t> & from)
{
    const int64_t few = fewOf(from);
    int32_t highest = 65535;
    while (highest > 0 && from[size_t(highest)] < few)
        --highest;
    return highest;
}

std::optional<float> clippedAt(const std::vector<int64_t> & from, float lowest)
{
    const int64_t few = fewOf(from);
    const float share = SMALLEST_SHARE * float(from[0]);
    const int32_t highest = highestOf(from);
    // Hot pixels of a long exposure can be above the value at which everything else clips.
    for (int32_t value = highest; float(value) > lowest && float(from[size_t(value) + 1]) <= share; --value)
    {
        const int32_t end_of_peak = int32_t(PEAK_WIDTH * float(value));
        const int64_t above = value == highest ? 0 : from[size_t(value) + 1];
        const int64_t peak = from[size_t(end_of_peak)] - above;
        const int64_t below = from[size_t(0.988f * float(value))] - from[size_t(end_of_peak)];
        if (float(peak) <= share || peak <= PEAK * below)
            continue;
        int32_t clip = value;
        while (from[size_t(clip)] - above < few)
            --clip;
        return float(clip);
    }
    return std::nullopt;
}
}

void setBlack(LinearizationInfo & levels, BlackOffsets black)
{
    levels.black_level = takeMean(black.pattern) + takeMean(black.columns) + takeMean(black.rows);
    levels.black_offsets = std::move(black);
}

float largestOffset(const BlackOffsets & offsets)
{
    return largest(offsets.pattern) + largest(offsets.columns) + largest(offsets.rows);
}

bool areUsable(const LinearizationInfo & levels)
{
    const BlackOffsets & offsets = levels.black_offsets;
    const auto fits = [](const std::vector<float> & values, int32_t count) { return values.empty() || int64_t(values.size()) == count; };
    return offsets.pattern_columns > 0 && offsets.pattern_rows > 0 &&
        offsets.pattern.size() == size_t(offsets.pattern_columns) * size_t(offsets.pattern_rows) &&
        fits(offsets.columns, levels.active_area.w) && fits(offsets.rows, levels.active_area.h) &&
        levels.white_level - levels.black_level - largestOffset(offsets) > 0.0f;
}

float clipLevel(const MosaicInfo & mosaic, const LinearizationInfo & levels, std::span<const std::byte> samples, int32_t samples_per_row)
{
    if (mosaic.data_format != SampleType::UInt16 || mosaic.pattern == MosaicInfo::PATTERN_LINEAR || !levels.linearization_table.empty())
        return levels.white_level;
    const float lowest = std::lerp(levels.black_level + largestOffset(levels.black_offsets), levels.white_level, 0.7f);
    std::optional<float> clipped;
    std::vector<int64_t> all(65537);
    for (const std::vector<int64_t> & from : countFromAbove(mosaic, levels.active_area, samples, samples_per_row))
    {
        std::ranges::transform(all, from, all.begin(), std::plus());
        if (const std::optional<float> level = clippedAt(from, lowest))
            clipped = std::min(clipped.value_or(*level), *level);
    }
    return clipped.value_or(std::max(float(highestOf(all)), levels.white_level));
}

EvenLevels evenLevels(const LinearizationInfo & levels, float clip_level)
{
    const float offset = largestOffset(levels.black_offsets);
    return {levels.black_level, std::min(levels.white_level, clip_level) - offset, clip_level - offset};
}

SampleReader::SampleReader(const MosaicInfo & mosaic, const LinearizationInfo & levels, std::span<const std::byte> samples, int32_t samples_per_row) :
    m_type(mosaic.data_format), m_samples(samples), m_samples_per_row(samples_per_row), m_area(levels.active_area), m_offsets(levels.black_offsets),
    m_table(m_type == SampleType::UInt8 ? 256 : 65536)
{
    const EvenLevels even = evenLevels(levels, clipLevel(mosaic, levels, samples, samples_per_row));
    const float scale = 1.0f / (even.white - even.black);
    m_highest = (even.highest - even.black) * scale;
    const std::vector<uint16_t> & curve = levels.linearization_table;
    for (size_t i = 0; i < m_table.size(); ++i)
        m_table[i] = ((curve.empty() ? float(i) : float(curve[std::min(i, curve.size() - 1)])) - even.black) * scale;
    m_has_offsets = false;
    for (std::vector<float> * offsets : {&m_offsets.pattern, &m_offsets.columns, &m_offsets.rows})
        for (float & offset : *offsets)
        {
            offset *= scale;
            m_has_offsets |= offset != 0.0f;
        }
}

template <typename Sample>
void SampleReader::look(int32_t x, int32_t y, std::span<float> values) const
{
    const std::byte * from = m_samples.data() + (size_t(m_area.y + y) * m_samples_per_row + m_area.x + x) * sizeof(Sample);
    for (float & value : values)
    {
        Sample sample;
        std::memcpy(&sample, from, sizeof(sample));
        from += sizeof(sample);
        value = m_table[sample];
    }
}

void SampleReader::read(int32_t x, int32_t y, std::span<float> values) const
{
    if (m_type == SampleType::UInt8)
        look<uint8_t>(x, y, values);
    else
        look<uint16_t>(x, y, values);
    if (m_has_offsets)
    {
        const float * pattern = &m_offsets.pattern[size_t(y % m_offsets.pattern_rows) * m_offsets.pattern_columns];
        const float of_row = m_offsets.rows.empty() ? 0.0f : m_offsets.rows[size_t(y)];
        for (size_t i = 0; i < values.size(); ++i)
        {
            const size_t column = size_t(x) + i;
            values[i] -= pattern[column % size_t(m_offsets.pattern_columns)] + of_row + (m_offsets.columns.empty() ? 0.0f : m_offsets.columns[column]);
        }
    }
    for (float & value : values)
        value = std::min(value, m_highest);
}
}
