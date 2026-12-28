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
    rawio::PhotoFiles photos{fromDisk()};
};
}

TEST_F(Rw2Files, GiveTheKnownSettings)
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
}

TEST_F(Rw2Files, TellTheDistortionOfTheLens)
{
    const auto info = photos.readInfo(save(makeRw2(rw2Samples())));
    ASSERT_TRUE(info && info->lens.distortion);
    EXPECT_EQ(info->lens.distortion_source, model::LensDataSource::File);
    const Eigen::Vector2d size(120.0, 112.0), middle = size / 2.0;
    const auto in_the_file = [](double r) { return r * (1.0 + (6359.0 * r * r + 5197.0 * std::pow(r, 4) - 4958.0 * std::pow(r, 6)) / 32768.0); };
    const auto straight = [&](double r) { return (info->lens.distortion->toStraight(middle + Eigen::Vector2d(0.6, 0.8) * r * 82.0, size) - middle).norm(); };
    for (const double r : {0.2, 0.5, 0.8})
        EXPECT_NEAR(straight(r) / straight(0.65), in_the_file(r) / in_the_file(0.65), 1e-3);
}

TEST_F(Rw2Files, SamplesThatAreTooLargeAreDamaged)
{
    const auto samples = photos.readSensorData(save(makeRw2(rw2Samples(false))));
    ASSERT_FALSE(samples);
    EXPECT_EQ(samples.error().code, model::ErrorCode::Corrupt);
}

/// The checksums are those of the samples that LibRaw 0.22.2 reads from the same bits.
TEST(Rw2Samples, AreTheKnownOnesInEachRawFormat)
{
    struct Kind
    {
        uint32_t raw_format, checksum;
        bool has_differences;
    };
    TemporaryFolder folder;
    for (const Kind & kind : {Kind{4, 1666266554, true}, Kind{5, 3087745242, false}, Kind{6, 4154863723, true}, Kind{8, 3637261706, false}})
    {
        SCOPED_TRACE(kind.raw_format);
        const auto samples = rawio::PhotoFiles(fromDisk()).readSensorData({folder.write("a.RW2", makeRw2(rw2Samples(kind.raw_format != 8), kind.raw_format))});
#ifndef RAWDECODE_PANASONIC_DIFFERENCE_CODING
        if (kind.has_differences)
        {
            ASSERT_FALSE(samples);
            EXPECT_EQ(samples.error().code, model::ErrorCode::Unsupported);
            continue;
        }
#endif
        ASSERT_TRUE(samples) << samples.error().message;
        EXPECT_EQ(crc32(0, reinterpret_cast<const Bytef *>(samples->data()), uInt(samples->size())), kind.checksum);
    }
}

TEST(OtherRw2Files, AreRefused)
{
    TemporaryFolder folder;
    const auto info = rawio::PhotoFiles(fromDisk()).readInfo({folder.write("a.RW2", makeRw2(rw2Samples(), 7))});
    ASSERT_FALSE(info);
    EXPECT_EQ(info.error().code, model::ErrorCode::Unsupported);
    EXPECT_NE(info.error().message.find("RawFormat 7"), std::string::npos);
}
