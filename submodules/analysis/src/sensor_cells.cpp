#include "sensor_cells.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <color/mosaic.h>

namespace analysis
{
namespace
{
const float CLIPPED = 0.97f;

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

/// Which colours the samples of a cell have. It repeats after two cells in each direction.
template <int32_t SIDE>
struct CellColours
{
    std::array<int32_t, size_t(SIDE * SIDE)> colours;
    Eigen::Vector3f counts = Eigen::Vector3f::Zero();

    CellColours(const color::MosaicInfo & mosaic, int32_t column, int32_t row)
    {
        for (int32_t i = 0; i < SIDE * SIDE; ++i)
        {
            colours[size_t(i)] = color::colourAt(mosaic, column * SIDE + i % SIDE, row * SIDE + i / SIDE);
            ++counts[colours[size_t(i)]];
        }
    }
};

template <int32_t SIDE, typename Sample>
SensorCells build(const model::SensorInfo & sensor, const std::byte * samples)
{
    const color::Rect2i & area = sensor.linearization.active_area;
    const std::array<CellColours<SIDE>, 4> kinds{{{sensor.mosaic, 0, 0}, {sensor.mosaic, 1, 0}, {sensor.mosaic, 0, 1}, {sensor.mosaic, 1, 1}}};
    const std::vector<float> levels = levelTable(sensor.linearization, size_t(1) << (8 * sizeof(Sample)));

    SensorCells cells;
    cells.size = {area.w / SIDE, area.h / SIDE};
    cells.green.resize(size_t(cells.size.width) * cells.size.height);
    cells.block_count = {cells.size.width / SensorCells::BLOCK_SIDE, cells.size.height / SensorCells::BLOCK_SIDE};
    cells.blocks.resize(size_t(cells.block_count.width) * cells.block_count.height);

    std::vector<Sample> rows(size_t(area.w) * SIDE);
    float * green = cells.green.data();
    for (int32_t y = 0; y < cells.size.height; ++y)
    {
        for (int32_t row = 0; row < SIDE; ++row)
        {
            const size_t at = size_t(area.y + y * SIDE + row) * sensor.size.width + area.x;
            std::memcpy(rows.data() + size_t(row) * area.w, samples + at * sizeof(Sample), size_t(area.w) * sizeof(Sample));
        }
        const int32_t block_y = y / SensorCells::BLOCK_SIDE;
        for (int32_t x = 0; x < cells.size.width; ++x)
        {
            const CellColours<SIDE> & kind = kinds[size_t((y & 1) * 2 + (x & 1))];
            std::array<float, size_t(SIDE * SIDE)> values;
            Eigen::Vector3f sum = Eigen::Vector3f::Zero();
            const Sample * sample = rows.data() + size_t(x) * SIDE;
            for (size_t row = 0, i = 0; row < SIDE; ++row, sample += area.w)
                for (size_t column = 0; column < SIDE; ++column, ++i)
                {
                    values[i] = levels[sample[column]];
                    sum[kind.colours[i]] += values[i];
                }
            sum = sum.cwiseQuotient(kind.counts);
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

model::SensorInfo asMosaic(model::SensorInfo sensor)
{
    sensor.mosaic.pattern = color::MosaicInfo::PATTERN_RGGB;
    return sensor;
}

/// Only the colour that a sensor with a mosaic would have at each place.
std::vector<std::byte> mosaicSamples(const model::SensorInfo & sensor, std::span<const std::byte> colours)
{
    const color::MosaicInfo mosaic = asMosaic(sensor).mosaic;
    const color::Rect2i & area = sensor.linearization.active_area;
    std::vector<std::byte> samples(colours.size() / 3);
    for (int32_t y = 0; y < area.h; ++y)
        for (int32_t x = 0; x < area.w; ++x)
        {
            const size_t at = size_t(area.y + y) * sensor.size.width + area.x + x;
            std::memcpy(&samples[at * 2], &colours[(at * 3 + size_t(color::colourAt(mosaic, x, y))) * 2], 2);
        }
    return samples;
}
}

model::Result<SensorCells> readCells(const model::SensorInfo & sensor, std::span<const std::byte> samples)
{
    const color::Rect2i & area = sensor.linearization.active_area;
    const bool is_wide = sensor.mosaic.data_format == color::SampleType::UInt16;
    if (sensor.mosaic.pattern == color::MosaicInfo::PATTERN_NON_SET)
        return std::unexpected(model::Error{model::ErrorCode::Unsupported, "the sensor has no colour mosaic"});
    const size_t colours = sensor.mosaic.pattern == color::MosaicInfo::PATTERN_LINEAR ? 3 : 1;
    if (sensor.size.width <= 0 || sensor.size.height <= 0 || area.x < 0 || area.y < 0 || area.w < color::cellSide(sensor.mosaic) || area.h < color::cellSide(sensor.mosaic) ||
        area.w > sensor.size.width - area.x || area.h > sensor.size.height - area.y ||
        !(sensor.linearization.white_level > sensor.linearization.black_level) ||
        samples.size() != size_t(sensor.size.width) * sensor.size.height * (is_wide ? 2 : 1) * colours)
        return std::unexpected(model::Error{model::ErrorCode::InvalidValue, "the samples do not match the sensor"});
    if (colours == 3)
        return is_wide ? readCells(asMosaic(sensor), mosaicSamples(sensor, samples)) :
            std::unexpected(model::Error{model::ErrorCode::Unsupported, "colours with 8 bits are not supported"});
    if (sensor.mosaic.pattern == color::MosaicInfo::PATTERN_XTRANS)
        return is_wide ? build<3, uint16_t>(sensor, samples.data()) : build<3, uint8_t>(sensor, samples.data());
    return is_wide ? build<2, uint16_t>(sensor, samples.data()) : build<2, uint8_t>(sensor, samples.data());
}
}
