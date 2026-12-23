#include "sensor_cells.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>

namespace analysis
{
namespace
{
const float CLIPPED = 0.97f;

/// Colour of the four samples of a cell: 0 red, 1 green, 2 blue.
std::array<int, 4> coloursOf(color::MosaicInfo::Pattern pattern)
{
    switch (pattern)
    {
    case color::MosaicInfo::PATTERN_RGGB: return {0, 1, 1, 2};
    case color::MosaicInfo::PATTERN_BGGR: return {2, 1, 1, 0};
    case color::MosaicInfo::PATTERN_GBRG: return {1, 2, 0, 1};
    case color::MosaicInfo::PATTERN_GRBG: return {1, 0, 2, 1};
    default: return {};
    }
}

/// Each possible sample as a share of the range between black and white.
std::vector<float> levelTable(const color::LinearizationInfo & levels, size_t value_count)
{
    std::vector<float> table(value_count);
    const auto & curve = levels.linearization_table;
    for (size_t i = 0; i < value_count; ++i)
    {
        const float value = curve.empty() ? float(i) : float(curve[std::min(i, curve.size() - 1)]);
        table[i] = (value - levels.black_level) / (levels.white_level - levels.black_level);
    }
    return table;
}

template <typename Sample>
SensorCells build(const model::SensorInfo & sensor, const std::byte * samples)
{
    const color::Rect2i & area = sensor.linearization.active_area;
    const std::array<int, 4> colours = coloursOf(sensor.mosaic.pattern);
    const std::vector<float> levels = levelTable(sensor.linearization, size_t(1) << (8 * sizeof(Sample)));

    SensorCells cells;
    cells.size = {area.w / 2, area.h / 2};
    cells.green.resize(size_t(cells.size.width) * cells.size.height);
    cells.block_count = {cells.size.width / SensorCells::BLOCK_SIDE, cells.size.height / SensorCells::BLOCK_SIDE};
    cells.blocks.resize(size_t(cells.block_count.width) * cells.block_count.height);

    std::vector<Sample> rows(size_t(area.w) * 2);
    float * green = cells.green.data();
    for (int32_t y = 0; y < cells.size.height; ++y)
    {
        for (int32_t row = 0; row < 2; ++row)
        {
            const size_t at = size_t(area.y + y * 2 + row) * sensor.size.width + area.x;
            std::memcpy(rows.data() + size_t(row) * area.w, samples + at * sizeof(Sample), size_t(area.w) * sizeof(Sample));
        }
        const int32_t block_y = y / SensorCells::BLOCK_SIDE;
        for (int32_t x = 0; x < cells.size.width; ++x)
        {
            const Sample * upper = rows.data() + size_t(x) * 2;
            const Sample * lower = upper + area.w;
            const std::array<float, 4> values{levels[upper[0]], levels[upper[1]], levels[lower[0]], levels[lower[1]]};
            Eigen::Vector3f sum = Eigen::Vector3f::Zero();
            for (int i = 0; i < 4; ++i)
                sum[colours[i]] += values[i];
            sum[1] /= 2.0f;
            *green++ = sum[1];
            const int32_t block_x = x / SensorCells::BLOCK_SIDE;
            if (block_x >= cells.block_count.width || block_y >= cells.block_count.height)
                continue;
            SensorCells::Block & block = cells.blocks[size_t(block_y) * cells.block_count.width + block_x];
            block.mean += sum;
            block.is_clipped |= *std::ranges::max_element(values) >= CLIPPED;
        }
    }
    for (SensorCells::Block & block : cells.blocks)
        block.mean /= float(SensorCells::BLOCK_SIDE * SensorCells::BLOCK_SIDE);
    return cells;
}
}

model::Result<SensorCells> readCells(const model::SensorInfo & sensor, std::span<const std::byte> samples)
{
    const color::Rect2i & area = sensor.linearization.active_area;
    const bool is_wide = sensor.mosaic.data_format == color::SampleType::UInt16;
    if (sensor.mosaic.pattern == color::MosaicInfo::PATTERN_NON_SET)
        return std::unexpected(model::Error{model::ErrorCode::Unsupported, "the sensor has no Bayer mosaic"});
    if (sensor.size.width <= 0 || sensor.size.height <= 0 || area.x < 0 || area.y < 0 || area.w < 2 || area.h < 2 ||
        area.w > sensor.size.width - area.x || area.h > sensor.size.height - area.y ||
        !(sensor.linearization.white_level > sensor.linearization.black_level) ||
        samples.size() != size_t(sensor.size.width) * sensor.size.height * (is_wide ? 2 : 1))
        return std::unexpected(model::Error{model::ErrorCode::InvalidValue, "the samples do not match the sensor"});
    return is_wide ? build<uint16_t>(sensor, samples.data()) : build<uint8_t>(sensor, samples.data());
}
}
