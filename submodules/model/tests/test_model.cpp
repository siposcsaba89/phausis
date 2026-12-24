#include <set>
#include <gtest/gtest.h>
#include <model/photo.h>
#include <model/tone.h>

TEST(Blacks, ReachTheOldRangeAndComeBack)
{
    EXPECT_FLOAT_EQ(model::blackPointOf(100.0f), -100.0f);
    EXPECT_FLOAT_EQ(model::blackPointOf(-100.0f), 100.0f);
    EXPECT_EQ(model::blacksFromOldShadows(5.0f), 0.0f);
    for (const float shadows : {-100.0f, -33.3f, 4.9f, 5.0f, 6.0f, 40.0f, 100.0f})
        EXPECT_NEAR(model::blackPointOf(model::blacksFromOldShadows(shadows)), shadows, 1e-4f);
}

TEST(PhotoId, RawAndJpegOfOneNameAreTwoPhotos)
{
    const model::PhotoId raw{"D:/photos/IMG_1.CR2"}, jpeg{"D:/photos/IMG_1.JPG"};
    EXPECT_NE(raw, jpeg);
    EXPECT_EQ((std::set<model::PhotoId>{raw, jpeg, raw}).size(), 2u);
}
