#include "analysis/photo_analysis.h"

#include <utility>
#include "neutral.h"
#include "sensor_cells.h"
#include "sharpness.h"

namespace analysis
{
PhotoAnalysis::PhotoAnalysis(std::shared_ptr<model::PhotoSource> source) : m_source(std::move(source)) {}

model::Result<model::PhotoFacts> PhotoAnalysis::analyse(const model::PhotoId & photo)
{
    const auto info = m_source->readInfo(photo);
    if (!info)
        return std::unexpected(info.error());
    const auto samples = m_source->readSensorData(photo);
    if (!samples)
        return std::unexpected(samples.error());
    const auto cells = readCells(info->sensor, *samples);
    if (!cells)
        return std::unexpected(cells.error());
    return model::PhotoFacts{estimateNeutral(*cells, info->own_profiles.front()), measureSharpness(*cells)};
}
}
