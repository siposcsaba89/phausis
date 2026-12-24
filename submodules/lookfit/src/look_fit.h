#pragma once

#include <atomic>
#include <functional>
#include <optional>
#include <span>
#include <vector>
#include <Eigen/Dense>
#include <model/look_fit.h>
#include "look_model.h"
#include "samples.h"

namespace lookfit
{
/// One look for several scenes. Each scene has its own exposure.
struct FittedLook
{
    LookModel model;
    std::vector<double> gains; /// of the scenes, the first one is 1
};

struct FittedLooks
{
    FittedLook matrix; /// matrix and curve
    FittedLook stage; /// matrix, curve and colour stage
};

/// Uses at most max_samples of each scene. The result stays near the start matrix, if there is one.
FittedLooks fitLooks(std::span<const Samples * const> scenes, int max_samples,
    const std::optional<Eigen::Matrix3d> & start, const std::atomic<bool> & stop);

using Prediction = std::function<Eigen::Vector3d(const Eigen::Vector3d & camera, double gain)>;

/// The exposure of a scene that was not in the fit.
double fitGain(const Prediction & predict, const Samples & samples, int max_samples);

model::LookError measureError(const Prediction & predict, double gain, const Samples & samples);
}
