#include "scene_tests.h"

#include <algorithm>
#include <color/look_check.h>

namespace lookfit
{
namespace
{
const int ALL_SAMPLES = 12000;
const int MIN_SAMPLES = 1000;

FittedLooks fitWithout(std::span<const PreparedPhoto> scenes, std::optional<size_t> left_out, const std::atomic<bool> & stop)
{
    std::vector<const Samples *> samples;
    std::optional<Eigen::Matrix3d> start;
    for (size_t i = 0; i < scenes.size(); ++i)
        if (i != left_out)
        {
            samples.push_back(&scenes[i].samples.fit);
            if (!start)
                start = scenes[i].start_matrix;
        }
    return fitLooks(samples, samplesPerScene(scenes.size()), start, stop);
}

model::LookError test(const Prediction & predict, const PhotoSamples & samples, int max_samples)
{
    return measureError(predict, fitGain(predict, samples.fit, max_samples), samples.test);
}
}

int samplesPerScene(size_t scenes)
{
    return std::max(MIN_SAMPLES, ALL_SAMPLES / int(scenes));
}

std::optional<TestedLooks> fitAndTest(std::span<const PreparedPhoto> scenes, const std::optional<color::CameraLookData> & present_look,
    const Parallel & parallel, const std::atomic<bool> & stop, const std::function<void()> & on_fit)
{
    std::optional<FittedLooks> looks;
    std::vector<SceneErrors> errors(scenes.size());
    const int max_samples = samplesPerScene(scenes.size());
    parallel(scenes.size() + 1, [&](size_t i) {
        if (stop)
            return;
        if (i == 0)
            looks = fitWithout(scenes, std::nullopt, stop);
        else
        {
            const PhotoSamples & samples = scenes[i - 1].samples;
            const FittedLooks others = fitWithout(scenes, i - 1, stop);
            errors[i - 1].matrix = test(others.matrix.model, samples, max_samples);
            errors[i - 1].stage = test(others.stage.model, samples, max_samples);
            if (present_look && !present_look->hue_sat_map)
                errors[i - 1].present = test([&](const Eigen::Vector3d & camera, double gain) -> Eigen::Vector3d {
                    return color::displayColour(*present_look, (gain * camera).cast<float>()).cast<double>();
                }, samples, max_samples);
        }
        on_fit();
    });
    if (stop || !looks)
        return std::nullopt;
    return TestedLooks{std::move(*looks), std::move(errors)};
}
}
