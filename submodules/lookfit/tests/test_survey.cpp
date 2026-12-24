#include <cmath>
#include <algorithm>
#include <functional>
#include <gtest/gtest.h>
#include <color/camera_look.h>
#include <lookfit/camera_look_fitter.h>
#include "synthetic_photo.h"

using model::LookGap;
using model::SkipReason;

namespace
{
class FakePhotos : public model::PhotoSource
{
public:
    using Change = std::function<void(model::PhotoInfo &)>;

    void add(unsigned scene, const Change & change = [](model::PhotoInfo &) {})
    {
        const Eigen::Vector3f neutral(0.5f, 1.0f, 0.6f);
        model::PhotoInfo info;
        info.as_shot_neutral = neutral;
        info.has_camera_previews = true;
        info.preview_colours = model::PreviewColours::Srgb;
        info.sensor.linearization.active_area = color::Rect2i(0, 0, 6000, 4000);
        info.sensor.mosaic.pattern = color::MosaicInfo::PATTERN_RGGB;
        info.metadata.model = "Test";
        info.metadata.picture_style = "Neutral";
        info.metadata.tone_adjusted = false;
        color::CameraProfile & profile = info.own_profiles.emplace_back();
        profile.calibration_temperatures = {3000.0f, 6500.0f};
        for (const float temperature : profile.calibration_temperatures)
            profile.T_ColorMatrices.push_back(color::colorMatrixFromForward(
                color::forwardMatrixFromSrgb(Eigen::Matrix3f::Identity()), temperature, neutral));
        change(info);
        ids.push_back({"photo " + std::to_string(ids.size())});
        m_photos.emplace(ids.back(), std::pair(info, scene));
    }

    model::Result<model::PhotoInfo> readInfo(const model::PhotoId & photo) override { return m_photos.at(photo).first; }
    model::Result<std::vector<std::byte>> readSensorData(const model::PhotoId &) override { return fail(); }
    model::Result<model::Image> readPreview(const model::PhotoId &, int32_t) override { return fail(); }

    /// With black bars above and below.
    model::Result<model::StoredThumbnail> readThumbnail(const std::filesystem::path & file, bool) override
    {
        const SyntheticScene scene(m_photos.at({file}).second);
        model::Image image{{160, 120}, model::OutputFormat::Rgb8, {}};
        for (int y = 0; y < 120; ++y)
            for (int x = 0; x < 160; ++x)
                for (const float value : scene(x / 160.0, (y - 7) / 160.0))
                    image.pixels.push_back(std::byte(y < 7 || y >= 113 ? 0 : int(255.0f * color::srgbEncode(value))));
        return model::StoredThumbnail{std::move(image)};
    }

    std::vector<model::PhotoId> ids;
private:
    static std::unexpected<model::Error> fail() { return std::unexpected(model::Error{model::ErrorCode::Unsupported, ""}); }

    std::map<model::PhotoId, std::pair<model::PhotoInfo, unsigned>> m_photos;
};

FakePhotos::Change style(const char * name, std::optional<bool> tone_adjusted)
{
    return [=](model::PhotoInfo & info) {
        info.metadata.picture_style = name;
        info.metadata.tone_adjusted = tone_adjusted;
    };
}

model::Result<model::LookSurvey> survey(const std::shared_ptr<FakePhotos> & photos, bool is_stopped = false)
{
    const std::atomic<bool> stop = is_stopped;
    return lookfit::CameraLookFitter(photos).survey({photos->ids, {{"Test", "Test II"}}}, stop, {});
}

bool contains(const std::vector<LookGap> & gaps, LookGap gap)
{
    return std::ranges::find(gaps, gap) != gaps.end();
}
}

TEST(LookSurvey, SuggestsTheLargestPlainGroupAndTakesEachSceneOnce)
{
    const auto photos = std::make_shared<FakePhotos>();
    for (unsigned scene = 1; scene <= 9; ++scene)
        photos->add(scene, style("Auto", scene % 2 ? std::optional(true) : std::nullopt));
    for (unsigned scene = 11; scene <= 16; ++scene)
        photos->add(scene, [&](model::PhotoInfo & info) { info.metadata.model = scene % 2 ? "Test" : "Test II"; });
    photos->add(11);
    photos->add(11, style("Neutral", true));

    const auto found = survey(photos);
    ASSERT_TRUE(found) << found.error().message;
    ASSERT_EQ(found->groups.size(), 2u);
    EXPECT_EQ(found->groups[0].picture_style, "Auto");
    EXPECT_EQ(found->groups[0].chosen.size(), 9u);
    EXPECT_TRUE(found->groups[0].may_have_tone_options);
    ASSERT_EQ(found->suggested, 1u);
    const model::LookGroup & neutral = found->groups[1];
    EXPECT_EQ(neutral.cameras, (std::vector<std::string>{"Test", "Test II"}));
    EXPECT_EQ(neutral.photo_count, 8u);
    EXPECT_EQ(neutral.chosen.size(), 6u);
    EXPECT_FALSE(neutral.may_have_tone_options);

    EXPECT_EQ(survey(photos, true).error().code, model::ErrorCode::Cancelled);
}

TEST(LookSurvey, LimitsTheNumberOfPhotosAndTakesPoorOnesLast)
{
    const auto photos = std::make_shared<FakePhotos>();
    for (unsigned scene = 1; scene <= 45; ++scene)
        photos->add(scene, [&](model::PhotoInfo & info) { info.metadata.iso = scene <= 3 ? 25600 : 100; });
    const auto found = survey(photos);
    ASSERT_TRUE(found) << found.error().message;
    const auto & chosen = found->groups.at(0).chosen;
    EXPECT_EQ(chosen.size(), model::LookRequest::MAX_PHOTOS);
    for (int i = 0; i < 3; ++i)
        EXPECT_EQ(std::ranges::find(chosen, photos->ids[i]), chosen.end());
}

TEST(LookSurvey, SaysWhatIsMissing)
{
    const auto photos = std::make_shared<FakePhotos>();
    const auto exposure = [](double shutter_seconds) {
        return [=](model::PhotoInfo & info) {
            info.metadata.iso = 100;
            info.metadata.aperture = 8.0;
            info.metadata.shutter_seconds = shutter_seconds;
        };
    };
    for (unsigned scene = 1; scene <= 4; ++scene)
        photos->add(scene, exposure(0.1));
    const auto indoor = survey(photos);
    ASSERT_TRUE(indoor) << indoor.error().message;
    EXPECT_TRUE(contains(indoor->groups.at(0).missing, LookGap::BrightOutdoor));
    EXPECT_TRUE(contains(indoor->groups.at(0).missing, LookGap::OtherLight));

    photos->add(5, exposure(0.002));
    EXPECT_FALSE(contains(survey(photos)->groups.at(0).missing, LookGap::BrightOutdoor));
}

TEST(LookSurvey, RefusesPhotosWithoutAPictureOfTheCamera)
{
    const std::pair<SkipReason, FakePhotos::Change> cases[] = {
        {SkipReason::ConvertedFile, [](model::PhotoInfo & info) { info.has_camera_previews = false; }},
        {SkipReason::Monochrome, style("Flat monochrome", false)},
        {SkipReason::CreativeFilter, [](model::PhotoInfo & info) { info.metadata.has_creative_filter = true; }},
        {SkipReason::UnknownColours, [](model::PhotoInfo & info) { info.preview_colours.reset(); }},
        {SkipReason::OtherSensor, [](model::PhotoInfo & info) { info.sensor.mosaic.pattern = color::MosaicInfo::PATTERN_XTRANS; }}};
    const auto photos = std::make_shared<FakePhotos>();
    for (const auto & [reason, change] : cases)
        photos->add(1, change);
    const auto found = survey(photos);
    ASSERT_TRUE(found) << found.error().message;
    EXPECT_TRUE(found->groups.empty());
    EXPECT_FALSE(found->suggested);
    ASSERT_EQ(found->skipped.size(), std::size(cases));
    for (size_t i = 0; i < std::size(cases); ++i)
        EXPECT_EQ(found->skipped[i].reason, cases[i].first);
}
