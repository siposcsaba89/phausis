#include <color/output_space.h>
#include <gtest/gtest.h>

using color::OutputSpace;

TEST(OutputSpace, HasThePublishedColours)
{
    // The Adobe RGB (1998) specification, 4.3.7.3, and the primaries in the Display P3 profile of Apple.
    const Eigen::Matrix3d adobe{{0.60974, 0.20528, 0.14919}, {0.31111, 0.62567, 0.06322}, {0.01947, 0.06087, 0.74457}};
    const Eigen::Matrix3d p3{{0.51512, 0.29198, 0.1571}, {0.2412, 0.69225, 0.06657}, {-0.00105, 0.04189, 0.78407}};
    EXPECT_TRUE(color::toXyzD50(OutputSpace::AdobeRgb).isApprox(adobe, 3e-5)) << color::toXyzD50(OutputSpace::AdobeRgb);
    EXPECT_TRUE(color::toXyzD50(OutputSpace::DisplayP3).isApprox(p3, 3e-5)) << color::toXyzD50(OutputSpace::DisplayP3);
    for (const auto & [space, name] : color::OUTPUT_SPACE_NAMES)
        EXPECT_TRUE((color::fromLinearSrgb(space) * Eigen::Vector3d::Ones()).isApprox(Eigen::Vector3d::Ones(), 1e-12)) << name;
}
