#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <random>
#include <gtest/gtest.h>
#include <analysis/photo_analysis.h>
#include <color/camera_look.h>
#include <color/mosaic.h>

namespace
{
const int WIDTH = 1200;
const int HEIGHT = 800;
const float BLACK = 500.0f;
const float WHITE = 15000.0f;

/// Camera colour at a place on the sensor, 1 is the white level.
using Scene = std::function<Eigen::Vector3f(float x, float y)>;

class FakeSource : public model::PhotoSource
{
public:
    FakeSource(const Scene & scene, float noise, const color::MosaicInfo & mosaic)
    {
        info.sensor.size = {WIDTH, HEIGHT};
        info.sensor.mosaic = mosaic;
        info.sensor.mosaic.data_format = color::SampleType::UInt16;
        info.sensor.linearization.black_level = BLACK;
        info.sensor.linearization.white_level = WHITE;
        info.sensor.linearization.active_area = color::Rect2i(0, 0, WIDTH, HEIGHT);

        const Eigen::Matrix3f forward = color::forwardMatrixFromSrgb(Eigen::Matrix3f::Identity());
        color::CameraProfile profile;
        profile.calibration_temperatures = {3000.0f, 6500.0f};
        profile.T_ColorMatrices = {color::colorMatrixFromForward(forward, 3000.0f, {0.8f, 1.0f, 0.35f}),
                                   color::colorMatrixFromForward(forward, 6500.0f, {0.5f, 1.0f, 0.7f})};
        info.own_profiles = {profile};

        std::mt19937 random(1);
        std::normal_distribution<float> normal;
        std::vector<uint16_t> values;
        for (int y = 0; y < HEIGHT; ++y)
            for (int x = 0; x < WIDTH; ++x)
            {
                const float level = scene(float(x), float(y))[color::colourAt(mosaic, x, y)];
                const float value = level + noise * std::sqrt(std::max(level, 0.0f)) * normal(random);
                values.push_back(uint16_t(std::clamp(BLACK + value * (WHITE - BLACK), 0.0f, WHITE)));
            }
        samples.resize(values.size() * sizeof(uint16_t));
        std::memcpy(samples.data(), values.data(), samples.size());
    }

    model::Result<model::PhotoInfo> readInfo(const model::PhotoId &) override { return info; }
    model::Result<std::vector<std::byte>> readSensorData(const model::PhotoId &) override { return samples; }
    model::Result<model::Image> readPreview(const model::PhotoId &, int32_t) override
    {
        return std::unexpected(model::Error{model::ErrorCode::NotFound, "no preview"});
    }

    model::PhotoInfo info;
    std::vector<std::byte> samples;
};

const color::MosaicInfo BAYER{.pattern = color::MosaicInfo::PATTERN_GRBG};
const color::MosaicInfo XTRANS{.pattern = color::MosaicInfo::PATTERN_XTRANS, .xtrans{
    1, 0, 1, 1, 2, 1, 2, 1, 2, 0, 1, 0, 1, 0, 1, 1, 2, 1, 1, 2, 1, 1, 0, 1, 0, 1, 0, 2, 1, 2, 1, 2, 1, 1, 0, 1}};

model::PhotoFacts factsOf(const Scene & scene, float noise = 0.005f, const color::MosaicInfo & mosaic = BAYER)
{
    const auto facts = analysis::PhotoAnalysis(std::make_shared<FakeSource>(scene, noise, mosaic)).analyse({"a.CR2"});
    EXPECT_TRUE(facts) << (facts ? "" : facts.error().message);
    return facts.value_or(model::PhotoFacts());
}

/// Dark and bright discs with edges of the given width in pixels.
float discs(float x, float y, float edge)
{
    const float dx = std::fmod(x, 90.0f) - 45.0f, dy = std::fmod(y, 90.0f) - 45.0f;
    return 0.25f + 0.15f * std::tanh((std::hypot(dx, dy) - 25.0f) / edge);
}

Scene greyDiscs(float edge)
{
    return [edge](float x, float y) { return Eigen::Vector3f::Constant(discs(x, y, edge)).eval(); };
}
}

TEST(Neutral, IsFoundNextToAStrongColour)
{
    const auto estimate = [](const Eigen::Vector3f & light) {
        return factsOf([&](float x, float y) {
            const Eigen::Vector3f surface = x < WIDTH * 0.4f ? Eigen::Vector3f(0.1f, 0.6f, 0.1f) : Eigen::Vector3f::Ones();
            return (light.cwiseProduct(surface) * discs(x, y, 4.0f)).eval();
        }).estimated_neutral.value_or(Eigen::Vector3f::Zero());
    };
    const Eigen::Vector3f daylight(0.5f, 1.0f, 0.7f), tungsten(0.8f, 1.0f, 0.35f);
    EXPECT_LT((estimate(daylight) - daylight).cwiseAbs().maxCoeff(), 0.06f) << estimate(daylight).transpose();
    /// Unusual light is corrected only in part, because it can also be the colour of the subject.
    const Eigen::Vector3f warm = estimate(tungsten);
    EXPECT_LT((warm - tungsten).norm(), (warm - daylight).norm()) << warm.transpose();
}

TEST(Neutral, IsTheSameForXTrans)
{
    const Eigen::Vector3f daylight(0.5f, 1.0f, 0.7f);
    const Scene scene = [&](float x, float y) { return (daylight * discs(x, y, 4.0f)).eval(); };
    const auto bayer = factsOf(scene).estimated_neutral, xtrans = factsOf(scene, 0.005f, XTRANS).estimated_neutral;
    ASSERT_TRUE(bayer && xtrans);
    EXPECT_LT((*bayer - *xtrans).cwiseAbs().maxCoeff(), 0.01f) << xtrans->transpose();
}

TEST(Neutral, IsEmptyForABlackPhoto)
{
    EXPECT_FALSE(factsOf([](float, float) { return Eigen::Vector3f::Zero().eval(); }).estimated_neutral);
}

TEST(Sharpness, FallsWithBlurAndIsNotRaisedByNoise)
{
    const float sharp = factsOf(greyDiscs(1.0f)).sharpness.value();
    const float soft = factsOf(greyDiscs(6.0f)).sharpness.value();
    const float blurred = factsOf(greyDiscs(15.0f)).sharpness.value();
    EXPECT_GT(sharp, soft * 1.5f);
    EXPECT_GT(soft, blurred);
    EXPECT_LT(factsOf(greyDiscs(6.0f), 0.04f).sharpness.value(), soft * 1.2f);
    EXPECT_GT(factsOf(greyDiscs(1.0f), 0.02f).sharpness.value(), soft * 1.5f);
    EXPECT_LT(factsOf([](float, float) { return Eigen::Vector3f::Constant(0.2f).eval(); }, 0.04f).sharpness.value(), 1.0f);
}

TEST(Sharpness, ASmallSharpSubjectIsEnough)
{
    const float everywhere = factsOf(greyDiscs(1.0f)).sharpness.value();
    const float subject = factsOf([](float x, float y) {
        const bool is_subject = std::abs(x - 600.0f) < 135.0f && std::abs(y - 400.0f) < 135.0f;
        return Eigen::Vector3f::Constant(discs(x, y, is_subject ? 1.0f : 15.0f)).eval();
    }).sharpness.value();
    EXPECT_GT(subject, everywhere * 0.8f);
}
