#include <random>
#include <gtest/gtest.h>
#include <color/look_check.h>
#include <color/srgb.h>
#include "look_fit.h"

using namespace lookfit;

namespace
{
const std::atomic<bool> NEVER{false};
const std::array<double, 4> GAINS{1.0, 2.5, 0.6, 1.4};

LookModel trueLook(bool has_stage)
{
    LookModel look{Eigen::Matrix3d::Identity(), ToneCurve(ToneCurve::Values::Zero()), std::nullopt};
    look.matrix << 1.6, -0.45, -0.15, -0.2, 1.5, -0.3, 0.05, -0.5, 1.45;
    ToneCurve::Values curve;
    for (int i = 0; i < ToneCurve::KNOTS; ++i)
        curve[i] = 1.0 - std::exp(-2.5 * std::pow(ToneCurve::knots()[i], 0.7));
    look.curve = ToneCurve(curve);
    if (has_stage)
    {
        look.stage.emplace();
        look.stage->chroma << 1.1, -0.1, 0.08, 1.3;
        look.stage->log_saturation << 0.0, -0.1, 0.0, 0.05, 0.1, 0.1;
    }
    return look;
}

std::vector<Samples> scenesOf(const LookModel & look, double outliers)
{
    std::mt19937 random(5);
    const auto unit = [&] { return double(random()) / 4294967296.0; };
    std::vector<Samples> scenes;
    for (const double gain : GAINS)
    {
        Samples & samples = scenes.emplace_back(Eigen::Matrix3Xf(3, 1500), Eigen::Matrix3Xf(3, 1500));
        for (int i = 0; i < 1500; ++i)
        {
            const Eigen::Vector3d camera = 0.5 * std::pow(0.02, unit()) / gain * Eigen::Vector3d(0.4 + unit(), 0.4 + unit(), 0.4 + unit());
            Eigen::Vector3d picture = look(camera, gain);
            if (unit() < outliers)
                picture = Eigen::Vector3d(unit(), unit(), unit());
            samples.camera.col(i) = camera.cast<float>();
            samples.picture.col(i) = picture.cast<float>();
        }
    }
    return scenes;
}

FittedLooks fit(const std::vector<Samples> & scenes)
{
    std::vector<const Samples *> pointers;
    for (const Samples & scene : scenes)
        pointers.push_back(&scene);
    return fitLooks(pointers, 1500, std::nullopt, NEVER);
}
}

TEST(LookFit, RecoversMatrixCurveAndGainsDespiteOutliers)
{
    const LookModel expected = trueLook(false);
    const FittedLook found = fit(scenesOf(expected, 0.1)).matrix;
    EXPECT_LT((found.model.matrix - expected.matrix).cwiseAbs().maxCoeff(), 0.01) << found.model.matrix;
    for (size_t i = 0; i < GAINS.size(); ++i)
        EXPECT_NEAR(found.gains[i] / GAINS[i], 1.0, 0.01);
    for (const double x : {0.01, 0.05, 0.2, 0.5})
        EXPECT_NEAR(found.model.curve(x), expected.curve(x), 0.005);
}

TEST(LookFit, RecoversTheColourStage)
{
    const LookModel expected = trueLook(true);
    const FittedLooks found = fit(scenesOf(expected, 0.1));
    const std::vector<Samples> clean = scenesOf(expected, 0.0);
    EXPECT_GT(measureError(found.matrix.model, 2.5, clean[1]).mean, 1.0f);
    EXPECT_LT(measureError(found.stage.model, 2.5, clean[1]).mean, 0.2f);
    EXPECT_NEAR(fitGain(found.stage.model, clean[1], 1500), 2.5, 0.02);
}

TEST(LookFit, SavedLookShowsTheSameAndGreyStaysGrey)
{
    const LookModel look = trueLook(true);
    const color::CameraLookData data = toLookData(look, 1.4, 0.8);
    EXPECT_FLOAT_EQ(data.curve_y.back(), 1.0f);
    for (const Eigen::Vector3d camera : {Eigen::Vector3d(0.1, 0.2, 0.15), Eigen::Vector3d(0.02, 0.03, 0.05)})
        EXPECT_LT(color::deltaE76(color::displayColour(data, camera.cast<float>()), look(camera, 1.4).cast<float>()), 0.5f);
    for (double level = 0.001; level < 1.0; level *= 1.3)
    {
        const Eigen::Vector3f shown = color::displayColour(data, Eigen::Vector3f::Constant(float(level)));
        EXPECT_LT(shown.maxCoeff() - shown.minCoeff(), 1e-4f);
    }
}
