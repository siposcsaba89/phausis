#include "learn_look.h"

#include <algorithm>
#include <cmath>
#include <color/look_check.h>
#include "statistics.h"

namespace lookfit
{
namespace
{
const size_t GOOD_SCENES = 5;
const size_t MIN_STAGE_SCENES = 4;
const float GOOD_ERROR = 3.0f;
const float GOOD_WORST_SCENE = 8.0f;
const float MAX_ERROR = 6.0f;
/// The simpler look is taken unless the other one is better by this. With few scenes a richer look only learns them.
const float NEEDED_IMPROVEMENT = 0.05f;

template <typename ErrorOf>
model::LookError meanError(const std::vector<SceneErrors> & scenes, const ErrorOf & error_of)
{
    model::LookError sum;
    for (const SceneErrors & scene : scenes)
    {
        const model::LookError error = error_of(scene);
        sum.mean += error.mean / float(scenes.size());
        sum.percentile_95 += error.percentile_95 / float(scenes.size());
    }
    return sum;
}

model::LookRating rate(const model::LookReport & report)
{
    const float worst = std::ranges::max(report.scenes, {}, [](const auto & scene) { return scene.error.mean; }).error.mean;
    if (!(report.error.mean <= MAX_ERROR))
        return model::LookRating::Refused;
    return report.scenes.size() >= GOOD_SCENES && report.error.mean <= GOOD_ERROR && worst <= GOOD_WORST_SCENE ?
        model::LookRating::Good : model::LookRating::Provisional;
}

std::vector<model::PhotoId> chooseExamples(std::vector<model::LookScene> scenes)
{
    std::ranges::sort(scenes, {}, [](const model::LookScene & scene) { return scene.error.mean; });
    return {scenes.front().photo, scenes[scenes.size() / 2].photo, scenes.back().photo};
}
}

color::CameraLookData lookData(const FittedLook & look, const std::vector<PreparedPhoto> & scenes)
{
    const double gain = median(look.gains);
    std::vector<double> brightest;
    for (size_t i = 0; i < scenes.size(); ++i)
    {
        const Eigen::Matrix3Xf & camera = scenes[i].samples.fit.camera;
        const Eigen::VectorXd values = (look.model.matrix * camera.leftCols(std::min<Eigen::Index>(camera.cols(),
            samplesPerScene(scenes.size()))).cast<double>()).colwise().maxCoeff();
        brightest.push_back(percentile(std::vector<double>(values.begin(), values.end()), 99.0) * look.gains[i]);
    }
    return toLookData(look.model, gain, median(std::move(brightest)) / gain);
}

model::LookReport makeReport(const LearnedLooks & learned, const model::LookRequest & request)
{
    model::LookReport report;
    report.skipped = learned.skipped;
    if (!learned.tested)
    {
        report.refusal = "there are photos of less than three different scenes";
        return report;
    }
    const std::vector<SceneErrors> & errors = learned.tested->errors;
    const model::LookError matrix = meanError(errors, [](const SceneErrors & scene) { return scene.matrix; });
    const model::LookError stage = meanError(errors, [](const SceneErrors & scene) { return scene.stage; });
    const bool has_stage = errors.size() >= MIN_STAGE_SCENES && stage.mean < matrix.mean - NEEDED_IMPROVEMENT;

    report.error = has_stage ? stage : matrix;
    if (errors.front().present)
        report.present_error = meanError(errors, [](const SceneErrors & scene) { return *scene.present; });
    for (size_t i = 0; i < errors.size(); ++i)
        report.scenes.push_back({learned.scenes[i].photo, has_stage ? errors[i].stage : errors[i].matrix, errors[i].present});
    report.examples = chooseExamples(report.scenes);
    report.rating = rate(report);
    if (report.rating == model::LookRating::Refused)
        return report;

    color::CameraLookData look = lookData(has_stage ? learned.tested->looks.stage : learned.tested->looks.matrix, learned.scenes);
    look.picture_style = request.picture_style;
    look.provisional = report.rating != model::LookRating::Good;
    if (const auto checked = color::checkLook(look); !checked)
    {
        report.rating = model::LookRating::Refused;
        report.refusal = checked.error();
        return report;
    }
    report.look = std::move(look);
    return report;
}
}
