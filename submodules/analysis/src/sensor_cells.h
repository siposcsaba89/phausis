#pragma once

#include <cstddef>
#include <span>
#include <vector>
#include <Eigen/Dense>
#include <model/photo.h>

namespace analysis
{
/// A photo in which each cell of the sensor, 2 x 2 samples or 3 x 3 for X-Trans, is one pixel. 0 is black and 1 the white level.
struct SensorCells
{
    model::Size size;
    std::vector<float> green; /// mean of the green samples

    static constexpr int BLOCK_SIDE = 16;
    struct Block
    {
        Eigen::Vector3f mean = Eigen::Vector3f::Zero();
        bool is_clipped = false;
    };
    model::Size block_count;
    std::vector<Block> blocks; /// of BLOCK_SIDE x BLOCK_SIDE cells
};

model::Result<SensorCells> readCells(const model::SensorInfo & sensor, std::span<const std::byte> samples);
}
