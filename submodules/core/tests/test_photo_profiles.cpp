#include "test_support.h"

namespace
{
core::PhotoProfiles profiles(const model::PhotoInfo & info, std::shared_ptr<const color::ProfileStore> from = store())
{
    return {std::make_shared<const model::PhotoInfo>(info), std::move(from)};
}
}

TEST(PhotoProfiles, RealOwnProfileIsTheDefault)
{
    model::PhotoInfo info = photoInfo();
    info.own_profile_is_approximate = false;
    info.metadata.picture_style = "Neutral";
    EXPECT_EQ(profiles(info).defaultId(), color::contentId(info.own_profiles[0]));
}

TEST(PhotoProfiles, ThenThePictureStyleThenTheCameraDefaultThenTheApproximateOne)
{
    model::PhotoInfo info = photoInfo();
    info.metadata.picture_style = "Neutral";
    EXPECT_EQ(profiles(info).defaultId(), NEUTRAL.id);
    info.metadata.picture_style = "Portrait";
    EXPECT_EQ(profiles(info).defaultId(), STANDARD.id);
    info.metadata.picture_style.reset();
    EXPECT_EQ(profiles(info).defaultId(), STANDARD.id);
    EXPECT_EQ(profiles(info, store({NEUTRAL})).defaultId(), core::APPROXIMATE_PROFILE);
    info.metadata.model = "ILCE-7M3";
    EXPECT_EQ(profiles(info).defaultId(), core::APPROXIMATE_PROFILE);
}

TEST(PhotoProfiles, ApproximateProfileHasTheSameNameForEveryPhoto)
{
    model::PhotoInfo other = photoInfo();
    other.own_profiles = {cameraProfile({0.6f, 1.0f, 0.6f})};
    const core::PhotoProfiles a = profiles(photoInfo(), store({})), b = profiles(other, store({}));
    EXPECT_EQ(color::toString(core::APPROXIMATE_PROFILE), "approximate@1");
    EXPECT_EQ(a.defaultId(), core::APPROXIMATE_PROFILE);
    EXPECT_EQ(b.defaultId(), core::APPROXIMATE_PROFILE);
    EXPECT_NE(color::contentId(*a.find(core::APPROXIMATE_PROFILE).value()),
              color::contentId(*b.find(core::APPROXIMATE_PROFILE).value()));
}

TEST(PhotoProfiles, ApproximateProfileOfThePhotoIsUsedBeforeOneOfTheStore)
{
    color::ProfileInfo same_name = STANDARD;
    same_name.id = core::APPROXIMATE_PROFILE;
    auto from = std::make_shared<FakeStore>();
    from->add(same_name, cameraProfile({0.6f, 1.0f, 0.6f}));
    const core::PhotoProfiles all = profiles(photoInfo(), from);
    EXPECT_EQ(all.list().size(), 1u);
    EXPECT_EQ(color::contentId(*all.find(core::APPROXIMATE_PROFILE).value()), color::contentId(cameraProfile()));
}

TEST(PhotoProfiles, RealOwnProfileIsNamedByItsContent)
{
    model::PhotoInfo info = photoInfo();
    info.own_profile_is_approximate = false;
    const core::PhotoProfiles all = profiles(info);
    EXPECT_EQ(all.list()[0].id, color::contentId(cameraProfile()));
    EXPECT_EQ(all.find(core::APPROXIMATE_PROFILE).error().code, ErrorCode::ProfileMissing);
}

TEST(PhotoProfiles, DefaultIsTheNewestVersionThatCanBeBuilt)
{
    color::ProfileInfo second = STANDARD, third = STANDARD;
    second.id.version = 2;
    third.id.version = 3;
    auto from = std::make_shared<FakeStore>();
    from->add(STANDARD).add(third, {}).add(second);
    EXPECT_EQ(profiles(photoInfo(), from).defaultId(), second.id);
}

TEST(PhotoProfiles, ListsOwnProfilesAndThoseOfTheCamera)
{
    const auto list = profiles(photoInfo()).list();
    ASSERT_EQ(list.size(), 3u);
    EXPECT_EQ(list[0].id, core::APPROXIMATE_PROFILE);
    EXPECT_TRUE(list[0].provisional);
    EXPECT_EQ(list[1], STANDARD);
    EXPECT_EQ(list[2], NEUTRAL);
}

TEST(PhotoProfiles, FindReturnsTheSameObject)
{
    const core::PhotoProfiles all = profiles(photoInfo());
    EXPECT_EQ(all.find(NEUTRAL.id).value(), all.find(NEUTRAL.id).value());
    EXPECT_NE(all.find(NEUTRAL.id).value(), all.find(STANDARD.id).value());
}

TEST(PhotoProfiles, MissingProfileIsReportedAndReplacedByTheDefault)
{
    const core::PhotoProfiles all = profiles(photoInfo());
    EXPECT_EQ(all.find({"Gone", 1}).error().code, ErrorCode::ProfileMissing);
    EXPECT_EQ(all.findOrDefault({"Gone", 1}), all.find(STANDARD.id).value());
}

TEST(PhotoProfiles, WithoutAsShotValueTheDefaultOfTheAppIsUsed)
{
    model::PhotoInfo info = photoInfo();
    info.as_shot_neutral.reset();
    EXPECT_NEAR(profiles(info).whiteBalance({}).temperature(), 5500.0f, 30.0f);
}
