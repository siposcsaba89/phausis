#include <gtest/gtest.h>
#include "alignment.h"
#include "samples.h"
#include "synthetic_photo.h"

using namespace lookfit;

namespace
{
const std::atomic<bool> NEVER{false};
const model::Size SIZE{1200, 800};

Plane draw(const SyntheticScene & scene, const std::function<Eigen::Vector2d(double, double)> & place)
{
    Plane plane(SIZE);
    for (int y = 0; y < SIZE.height; ++y)
        for (int x = 0; x < SIZE.width; ++x)
        {
            const Eigen::Vector2d at = place(x, y);
            plane.row(y)[x] = scene(at.x() / SIZE.width, at.y() / SIZE.width).mean();
        }
    return plane;
}
}

TEST(Alignment, FindsTurnScaleShiftAndDistortion)
{
    const SyntheticScene scene(3);
    const Plane raw = draw(scene, [](double x, double y) { return Eigen::Vector2d(x, y); });
    const auto expected = [](double x, double y) {
        const Eigen::Vector2d middle(SIZE.width / 2.0, SIZE.height / 2.0);
        const Eigen::Vector2d from = (Eigen::Vector2d(x, y) - middle) / 1.02;
        const double r2 = from.squaredNorm() / (middle.x() * middle.x());
        return Eigen::Vector2d(middle + from * (1.0 + 0.012 * r2) + Eigen::Vector2d(7.3, -4.6));
    };
    const Plane picture = draw(scene, expected);

    for (const int turns : {0, 1, 2, 3})
    {
        const RoughMatch rough = matchRoughly(picture, turned(raw, turns));
        EXPECT_EQ(rough.quarter_turns, (4 - turns) % 4);
        EXPECT_GT(rough.correlation, 0.9);
        const FineMatch fine = matchFinely(picture, raw, rough.alignment, NEVER);
        ASSERT_TRUE(fine.residual);
        EXPECT_LT(*fine.residual, 0.3);
        for (const Eigen::Vector2d at : {Eigen::Vector2d(150, 100), Eigen::Vector2d(600, 400), Eigen::Vector2d(1000, 700)})
            EXPECT_LT((fine.alignment(at) - expected(at.x(), at.y())).norm(), 0.3) << at.transpose();
    }
}

TEST(Alignment, RefusesThePictureOfAnotherPhoto)
{
    const SyntheticScene scene(1), other(2);
    SyntheticSource source;
    source.photos.insert({{"same"}, {scene, contrastLook, 1.0f}});
    source.photos.insert({{"other"}, {scene, contrastLook, 1.0f, &other}});
    model::LookRequest request;
    request.cameras = {"Test"};
    EXPECT_TRUE(preparePhoto(source, {"same"}, request, NEVER));
    const auto refused = preparePhoto(source, {"other"}, request, NEVER);
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error(), model::SkipReason::NoMatch);
}
