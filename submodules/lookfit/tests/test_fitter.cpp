#include <thread>
#include <gtest/gtest.h>
#include <lookfit/camera_look_fitter.h>
#include "synthetic_photo.h"

namespace
{
model::PhotoId photoId(int number)
{
    return {"photo " + std::to_string(number)};
}

void onThreads(size_t count, const std::function<void(size_t)> & function)
{
    std::atomic<size_t> next = 0;
    std::vector<std::jthread> threads;
    for (int i = 0; i < 4; ++i)
        threads.emplace_back([&] {
            for (size_t at = next++; at < count; at = next++)
                function(at);
        });
}

struct Fixture
{
    explicit Fixture(int count)
    {
        for (int i = 0; i < count; ++i)
            add(SyntheticPhoto(SyntheticScene(unsigned(i + 1)), contrastLook, 0.8f + 0.15f * float(i)));
        request.cameras = {"Test"};
    }

    void add(SyntheticPhoto photo)
    {
        request.photos.push_back(photoId(int(request.photos.size())));
        source->photos.emplace(request.photos.back(), std::move(photo));
    }

    model::Result<model::LookReport> fit()
    {
        return lookfit::CameraLookFitter(source, onThreads).fit(request, stop, [&](const model::LookProgress & p) { share = p.share; });
    }

    std::shared_ptr<SyntheticSource> source = std::make_shared<SyntheticSource>();
    model::LookRequest request;
    std::atomic<bool> stop = false;
    float share = 0.0f;
};
}

TEST(CameraLookFitter, SixScenesGiveAGoodLook)
{
    Fixture six(6);
    six.add(SyntheticPhoto(SyntheticScene(1), contrastLook, 1.0f));
    six.request.present_look = color::CameraLookData{
        .camera_to_srgb = cameraMatrix(), .curve_x = {0.0f, 1.0f}, .curve_y = {0.0f, 1.0f}};
    const auto report = six.fit();
    ASSERT_TRUE(report) << report.error().message;
    ASSERT_TRUE(report->present_error);
    EXPECT_GT(report->present_error->mean, report->error.mean + 1.0f);
    EXPECT_EQ(report->rating, model::LookRating::Good) << report->refusal << report->error.mean;
    ASSERT_TRUE(report->look);
    EXPECT_LT((report->look->camera_to_srgb - cameraMatrix()).cwiseAbs().maxCoeff(), 0.05f) << report->look->camera_to_srgb;
    EXPECT_EQ(report->scenes.size(), 6u);
    ASSERT_EQ(report->skipped.size(), 1u);
    EXPECT_EQ(report->skipped[0].photo, photoId(6));
    EXPECT_EQ(report->skipped[0].reason, model::SkipReason::SameScene);
    EXPECT_LE(six.share, 1.0f);

    six.stop = true;
    const auto stopped = six.fit();
    ASSERT_FALSE(stopped);
    EXPECT_EQ(stopped.error().code, model::ErrorCode::Cancelled);
}

TEST(CameraLookFitter, TwoScenesAreRefused)
{
    const auto report = Fixture(2).fit();
    ASSERT_TRUE(report) << report.error().message;
    EXPECT_EQ(report->rating, model::LookRating::Refused);
    EXPECT_FALSE(report->look);
}

TEST(CameraLookFitter, LeavesOutASceneThatNoLookPredicts)
{
    Fixture photos(6);
    photos.add(SyntheticPhoto(SyntheticScene(20), [](const Eigen::Vector3f & linear) -> Eigen::Vector3f {
        return contrastLook({linear[2], 0.6f * linear[1], linear[0]});
    }, 1.0f));
    const auto report = photos.fit();
    ASSERT_TRUE(report) << report.error().message;
    ASSERT_EQ(report->skipped.size(), 1u);
    EXPECT_EQ(report->skipped[0].photo, photoId(6));
    EXPECT_EQ(report->skipped[0].reason, model::SkipReason::Extreme);
    EXPECT_EQ(report->rating, model::LookRating::Good) << report->error.mean;
}
