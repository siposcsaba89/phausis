#include "look_fit.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <color/srgb.h>
#include "look_problem.h"
#include "statistics.h"

namespace lookfit
{
namespace
{
const double START_PULL = 0.1;
const int MAX_STEPS = 200;
}

FittedLooks fitLooks(std::span<const Samples * const> scenes, int max_samples,
    const std::optional<Eigen::Matrix3d> & start, const std::atomic<bool> & stop)
{
    const Eigen::Matrix3d base = start.value_or(Eigen::Matrix3d::Identity());
    std::vector<LookProblem::Pixel> pixels;
    for (int scene = 0; scene < int(scenes.size()); ++scene)
        for (int i = 0; i < std::min<int>(max_samples, int(scenes[scene]->camera.cols())); ++i)
            pixels.push_back({base * scenes[scene]->camera.col(i).cast<double>(),
                              scenes[scene]->picture.col(i).cast<double>(), scene});

    const LookProblem problem(std::move(pixels), int(scenes.size()), start ? START_PULL : 0.0);
    const CostFunction cost = [&](const Eigen::VectorXd & parameters, NormalEquations * equations) {
        return problem.cost(parameters, equations);
    };
    const Eigen::VectorXd matrix = minimise(cost, problem.start(), MAX_STEPS, stop);
    const Eigen::VectorXd stage = minimise(cost, problem.withStage(matrix), MAX_STEPS, stop);
    FittedLooks looks{problem.lookOf(matrix), problem.lookOf(stage)};
    looks.matrix.model.matrix *= base;
    looks.stage.model.matrix *= base;
    return looks;
}

double fitGain(const Prediction & predict, const Samples & samples, int max_samples)
{
    const int count = std::min<int>(max_samples, int(samples.camera.cols()));
    return std::exp(minimiseOnInterval([&](double log_gain) {
        double cost = 0.0;
        for (int i = 0; i < count; ++i)
            for (double r : (predict(samples.camera.col(i).cast<double>(), std::exp(log_gain)) -
                samples.picture.col(i).cast<double>()).eval())
                cost += LookProblem::LOSS.cost(r);
        return cost;
    }, -4.0, 4.0, 1e-5));
}

model::LookError measureError(const Prediction & predict, double gain, const Samples & samples)
{
    std::vector<float> errors(samples.camera.cols());
    double sum = 0.0;
    for (size_t i = 0; i < errors.size(); ++i)
    {
        errors[i] = color::deltaE76(predict(samples.camera.col(i).cast<double>(), gain).cast<float>(), samples.picture.col(i));
        sum += errors[i];
    }
    return {float(sum / double(errors.size())), percentile(std::move(errors), 95.0)};
}
}
