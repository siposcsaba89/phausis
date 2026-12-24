#pragma once

#include <atomic>
#include <functional>
#include <optional>
#include <span>
#include <vector>
#include <lookfit/camera_look_fitter.h>
#include "look_fit.h"

namespace lookfit
{
/// Errors on a scene that was not in the fit.
struct SceneErrors
{
    model::LookError matrix;
    model::LookError stage;
    std::optional<model::LookError> present;
};

struct TestedLooks
{
    FittedLooks looks; /// from all scenes
    std::vector<SceneErrors> errors; /// in the order of the scenes
};

/// Fits all scenes, and once more without each of them. Needs at least two scenes. Empty when it is
/// stopped. The last argument is called after each fit, from any thread.
std::optional<TestedLooks> fitAndTest(std::span<const PreparedPhoto> scenes, const std::optional<color::CameraLookData> & present_look,
    const Parallel & parallel, const std::atomic<bool> & stop, const std::function<void()> & on_fit);

/// Samples of each scene that a fit uses.
int samplesPerScene(size_t scenes);
}
