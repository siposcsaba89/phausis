#include <rawio/photo_files.h>
#include <zlib.h>
#include "photo_builder.h"

namespace
{
class Rw2Files : public testing::Test
{
protected:
    void SetUp() override
    {
#ifndef RAWDECODE_PANASONIC_DIFFERENCE_CODING
        GTEST_SKIP() << "built without PIXELLIGHT_PANASONIC_DIFFERENCE_CODING";
#endif
    }
    model::PhotoId save(const Bytes & data) { return {folder.write("a.RW2", data)}; }

    TemporaryFolder folder;
    rawio::PhotoFiles photos;
};
}

TEST_F(Rw2Files, GiveTheKnownSamplesAndSettings)
{
    const auto photo = save(makeRw2(rw2Samples()));
    const auto info = photos.readInfo(photo);
    ASSERT_TRUE(info) << info.error().message;
    EXPECT_EQ(info->orientation, color::Orientation::Rotate270);
    EXPECT_EQ(info->sensor.mosaic.pattern, color::MosaicInfo::PATTERN_BGGR);
    const color::Rect2i & area = info->sensor.linearization.active_area;
    EXPECT_EQ((std::array{area.x, area.y, area.w, area.h}), (std::array{8, 4, 120, 112}));
    EXPECT_EQ(info->sensor.linearization.black_level, 144.0f);
    EXPECT_EQ(info->sensor.linearization.white_level, 4095.0f);
    EXPECT_FLOAT_EQ(info->as_shot_neutral->x(), 0.5f);
    EXPECT_EQ(info->own_profiles[0].calibration_temperatures, (std::vector{3200.0f, 5200.0f}));
    EXPECT_FALSE(info->colours_are_approximate);
    EXPECT_EQ(info->metadata.iso, 6400);
    EXPECT_EQ(info->metadata.lens, "LUMIX G 20/F1.7");
    EXPECT_EQ(info->metadata.picture_style, "Vivid");
    EXPECT_EQ(info->metadata.tone_adjusted, true);
    EXPECT_EQ(photos.readPreview(photo, 0)->size.width, 40);

    const auto samples = photos.readSensorData(photo);
    ASSERT_TRUE(samples) << samples.error().message;
    const uint32_t checksum_of_libraw = 1666266554;
    EXPECT_EQ(crc32(0, reinterpret_cast<const Bytef *>(samples->data()), uInt(samples->size())), checksum_of_libraw);
}

TEST_F(Rw2Files, SamplesThatAreTooLargeAreDamaged)
{
    const auto samples = photos.readSensorData(save(makeRw2(rw2Samples(false))));
    ASSERT_FALSE(samples);
    EXPECT_EQ(samples.error().code, model::ErrorCode::Corrupt);
}

TEST(OtherRw2Files, AreRefused)
{
    TemporaryFolder folder;
    for (const uint32_t raw_format : {5, 6, 8})
    {
        const auto info = rawio::PhotoFiles().readInfo({folder.write("a.RW2", makeRw2(rw2Samples(), raw_format))});
        ASSERT_FALSE(info);
        EXPECT_EQ(info.error().code, model::ErrorCode::Unsupported);
        EXPECT_NE(info.error().message.find("RawFormat " + std::to_string(raw_format)), std::string::npos);
    }
}
