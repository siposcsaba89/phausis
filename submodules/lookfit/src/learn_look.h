#pragma once

#include <atomic>
#include <optional>
#include <vector>
#include <lookfit/camera_look_fitter.h>
#include "scene_tests.h"

namespace lookfit
{
struct LearnedLooks
{
    std::vector<PreparedPhoto> scenes; /// one photo of each scene that was used
    std::optional<TestedLooks> tested; /// empty with less than three scenes
    std::vector<model::SkippedPhoto> skipped;
};

/// Fails only when it is stopped.
model::Result<LearnedLooks> learnLooks(model::PhotoSource & source, const model::LookRequest & request,
    const Parallel & parallel, const std::atomic<bool> & stop, const model::LookProgressFunction & progress);

color::CameraLookData lookData(const FittedLook & look, const std::vector<PreparedPhoto> & scenes);

/// Chooses between the two looks and rates it.
model::LookReport makeReport(const LearnedLooks & learned, const model::LookRequest & request);
}
