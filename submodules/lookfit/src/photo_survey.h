#pragma once

#include <atomic>
#include <lookfit/camera_look_fitter.h>

namespace lookfit
{
/// Fails only when it is stopped.
model::Result<model::LookSurvey> surveyPhotos(model::PhotoSource & source, const model::LookSurveyRequest & request,
    const Parallel & parallel, const std::atomic<bool> & stop, const model::LookProgressFunction & progress);
}
