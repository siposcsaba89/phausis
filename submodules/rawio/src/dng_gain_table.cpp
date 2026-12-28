#include <dng_gain_table.h>

#include <algorithm>
#include <cmath>
#include <dng_gain_map.h>

namespace rawio
{
namespace
{
const int64_t MOST_VALUES = 1 << 22;
}

std::shared_ptr<const color::GainTable> readGainTable(const dng_negative & negative, float exposure)
{
    const std::shared_ptr<const dng_gain_table_map> source = negative.ShareProfileGainTableMap();
    if (!source)
        return nullptr;
    const auto step = [](int32 points, double spacing) { return points > 1 ? spacing : 1.0; };
    color::GainTable table;
    table.grid = {source->Points().h, source->Points().v, {source->Origin().h, source->Origin().v},
        {step(source->Points().h, source->Spacing().h), step(source->Points().v, source->Spacing().v)}};
    table.levels = int32_t(source->NumTablePoints());
    table.gamma = source->Gamma();
    for (size_t i = 0; i < table.weights.size(); ++i)
        table.weights[i] = source->MapInputWeights()[i] * std::exp2(exposure);
    const color::PointGrid & grid = table.grid;
    if (grid.columns < 1 || grid.rows < 1 || table.levels < 1 || int64_t(grid.columns) * grid.rows > MOST_VALUES / table.levels ||
        !grid.first.allFinite() || !grid.step.allFinite() || grid.step.minCoeff() <= 0.0 || !(table.gamma > 0.0f) ||
        !std::ranges::all_of(table.weights, [](float weight) { return std::isfinite(weight); }))
        return nullptr;
    for (int32_t row = 0; row < grid.rows; ++row)
        for (int32_t column = 0; column < grid.columns; ++column)
            for (int32_t level = 0; level < table.levels; ++level)
                table.gains.push_back(source->Entry(uint32(row), uint32(column), uint32(level)));
    if (!std::ranges::all_of(table.gains, [](float gain) { return std::isfinite(gain) && gain >= 0.0f; }))
        return nullptr;
    return std::make_shared<const color::GainTable>(std::move(table));
}
}
