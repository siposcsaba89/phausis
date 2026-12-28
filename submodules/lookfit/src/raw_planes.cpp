#include "photo_planes.h"

#include <algorithm>
#include <cstdint>
#include <vector>
#include <color/levels.h>
#include <color/mosaic.h>

namespace lookfit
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
    default: return {1, 0, 2, 1};
    }
}

bool matches(const model::SensorInfo & sensor, size_t bytes)
{
    const color::Rect2i & area = sensor.linearization.active_area;
    return sensor.size.width > 0 && sensor.size.height > 0 && area.x >= 0 && area.y >= 0 && area.w >= 4 && area.h >= 4 &&
        area.w <= sensor.size.width - area.x && area.h <= sensor.size.height - area.y &&
        color::areUsable(sensor.linearization) &&
        bytes == size_t(sensor.size.width) * sensor.size.height * sizeof(uint16_t);
}
}

model::Result<RawPlanes> readRaw(const model::SensorInfo & sensor, std::span<const std::byte> samples,
    const Eigen::Vector3f & neutral, model::Size target)
{
    if (!color::isBayer(sensor.mosaic) || sensor.mosaic.data_format != color::SampleType::UInt16)
        return std::unexpected(model::Error{model::ErrorCode::Unsupported, "the sensor data are of another kind"});
    if (!matches(sensor, samples.size()) || !(neutral.minCoeff() > 0.0f))
        return std::unexpected(model::Error{model::ErrorCode::InvalidValue, "the samples do not match the sensor"});

    const color::SampleReader reader(sensor.mosaic, sensor.linearization, samples, sensor.size.width);
    const std::array<int, 4> colours = coloursOf(sensor.mosaic.pattern);
    const model::Size cells{sensor.linearization.active_area.w / 2, sensor.linearization.active_area.h / 2};
    std::array<RowReducer, 4> reducers{RowReducer(cells, target), RowReducer(cells, target), RowReducer(cells, target),
                                       RowReducer(cells, target)};
    std::array<std::vector<float>, 4> planes;
    std::vector<float> row(size_t(cells.width) * 2), part(row.size());
    const auto add = [&](int y, float weight) {
        reader.read(0, y, part);
        for (size_t x = 0; x < row.size(); ++x)
            row[x] += weight * part[x];
    };
    // The samples of a cell lie beside its middle. Mixing in a quarter of the neighbour moves all colours to the middle.
    for (int y = 0; y < cells.height; ++y)
    {
        for (auto & plane : planes)
            plane.assign(size_t(cells.width), 0.0f);
        for (int late_y = 0; late_y < 2; ++late_y)
        {
            std::ranges::fill(row, 0.0f);
            add(y * 2 + late_y, 0.75f);
            add(std::clamp(late_y ? y - 1 : y + 1, 0, cells.height - 1) * 2 + late_y, 0.25f);
            for (int late_x = 0; late_x < 2; ++late_x)
            {
                const int colour = colours[late_y * 2 + late_x];
                const float share = colour == 1 ? 0.5f : 1.0f;
                for (int x = 0; x < cells.width; ++x)
                {
                    const int other = std::clamp(late_x ? x - 1 : x + 1, 0, cells.width - 1);
                    planes[colour][x] += share * (0.75f * row[x * 2 + late_x] + 0.25f * row[other * 2 + late_x]);
                }
            }
        }
        for (int x = 0; x < cells.width; ++x)
        {
            planes[3][x] = std::max({planes[0][x], planes[1][x], planes[2][x]}) >= CLIPPED ? 1.0f : 0.0f;
            for (int c = 0; c < 3; ++c)
                planes[c][x] /= neutral[c];
        }
        for (int i = 0; i < 4; ++i)
            reducers[i].add(planes[i].data());
    }
    return RawPlanes{{reducers[0].take(), reducers[1].take(), reducers[2].take()}, reducers[3].take()};
}
}
