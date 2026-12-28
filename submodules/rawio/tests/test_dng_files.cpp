#include <cmath>
#include <rawio/photo_files.h>
#include "photo_builder.h"

using model::ErrorCode;

namespace
{
class DngFiles : public testing::Test
{
protected:
    model::PhotoId save(const Bytes & data) { return {folder.write("a.dng", data)}; }
    model::PhotoId save(const ChangeTags & change) { return save(makeDng(testSamples(), change)); }

    TemporaryFolder folder;
    rawio::PhotoFiles photos{fromDisk()};
};

const std::vector<double> SECOND_MATRIX = {0.7, -0.1, -0.05, -0.4, 1.2, 0.2, -0.05, 0.2, 0.7};
const std::vector<double> FORWARD_MATRIX = {0.6, 0.25, 0.11, 0.25, 0.7, 0.05, 0.02, 0.05, 0.75};
}

TEST_F(DngFiles, AFileIsReadCompletely)
{
    const auto samples = testSamples();
    const auto photo = save(makeDng(samples));
    const auto info = photos.readInfo(photo);
    ASSERT_TRUE(info) << info.error().message;
    EXPECT_EQ(info->metadata.make, "Maker");
    EXPECT_EQ(info->metadata.model, "Camera One");
    EXPECT_EQ(info->metadata.lens, "Test 50mm");
    EXPECT_FALSE(info->metadata.picture_style);
    EXPECT_EQ(info->orientation, color::Orientation::Rotate180);
    EXPECT_EQ(info->sensor.size, (model::Size{RAW_WIDTH, RAW_HEIGHT}));
    EXPECT_EQ(info->sensor.mosaic.pattern, color::MosaicInfo::PATTERN_RGGB);
    EXPECT_EQ(info->sensor.mosaic.data_format, color::SampleType::UInt16);
    const color::Rect2i & area = info->sensor.linearization.active_area;
    EXPECT_EQ((std::array{area.x, area.y, area.w, area.h}), (std::array{4, 2, 60, 44}));
    EXPECT_EQ(info->sensor.linearization.black_level, 256.0f);
    EXPECT_EQ(info->sensor.linearization.white_level, 15000.0f);
    ASSERT_TRUE(info->as_shot_neutral);
    EXPECT_FLOAT_EQ(info->as_shot_neutral->x(), 0.5f);
    EXPECT_FALSE(info->own_profile_is_approximate);
    EXPECT_FALSE(info->has_camera_previews);
    ASSERT_EQ(info->own_profiles.size(), 2u);
    const color::CameraProfile & profile = info->own_profiles[0];
    EXPECT_FALSE(profile.is_natural);
    EXPECT_TRUE(info->own_profiles[1].is_natural);
    EXPECT_EQ(profile.T_ColorMatrices.size(), 2u);
    EXPECT_EQ(profile.T_CameraCalibrations.size(), 2u);
    EXPECT_EQ(profile.calibration_temperatures, (std::vector{5000.0f, 5000.0f}));
    EXPECT_TRUE(profile.T_ForwardMatrices.empty());

    const auto data = photos.readSensorData(photo);
    ASSERT_TRUE(data) << data.error().message;
    EXPECT_EQ(toShorts(*data), samples);

    const auto preview = photos.readPreview(photo, 800);
    ASSERT_TRUE(preview) << preview.error().message;
    EXPECT_EQ(preview->size, (model::Size{40, 30}));
    EXPECT_EQ(preview->pixels.size(), 40u * 30u * 3u);
}

TEST_F(DngFiles, EightBitSamplesStayEightBit)
{
    std::vector<uint16_t> samples = testSamples(0, 256);
    const auto photo = save(makeDng(samples, [](Directory & root) { root.longs(0xC61A, {0}); }, 8));
    const auto info = photos.readInfo(photo);
    ASSERT_TRUE(info) << info.error().message;
    EXPECT_EQ(info->sensor.mosaic.data_format, color::SampleType::UInt8);
    const auto data = photos.readSensorData(photo);
    ASSERT_TRUE(data) << data.error().message;
    ASSERT_EQ(data->size(), samples.size());
    for (size_t i = 0; i < samples.size(); ++i)
        ASSERT_EQ(std::to_integer<int>((*data)[i]), samples[i]);
}

TEST_F(DngFiles, ReadsTheBlackOfEveryPlace)
{
    std::vector<double> columns(60, 0.0), rows(44, 1.0);
    columns[7] = 6.0;
    rows[3] = -10.0;
    const auto change = [&](Directory & root) {
        root.shorts(0xC619, {2, 2}).longs(0xC61A, {200, 210, 220, 250}).fractions(0xC61B, columns).fractions(0xC61C, rows);
    };
    const auto info = photos.readInfo(save(change));
    ASSERT_TRUE(info) << info.error().message;
    const color::LinearizationInfo & levels = info->sensor.linearization;
    const color::BlackOffsets & offsets = levels.black_offsets;
    ASSERT_EQ(offsets.pattern.size(), 4u);
    ASSERT_EQ(offsets.columns.size(), 60u);
    ASSERT_EQ(offsets.rows.size(), 44u);
    EXPECT_NEAR(levels.black_level + offsets.pattern[2] + offsets.columns[0] + offsets.rows[0], 221.0f, 1e-3f);
    EXPECT_NEAR(levels.black_level + offsets.pattern[3] + offsets.columns[7] + offsets.rows[3], 246.0f, 1e-3f);

    columns.pop_back();
    const auto damaged = photos.readInfo(save(change));
    ASSERT_FALSE(damaged);
    EXPECT_EQ(damaged.error().code, ErrorCode::Corrupt);
}

TEST_F(DngFiles, EveryBayerPatternIsRecognised)
{
    const std::pair<Bytes, color::MosaicInfo::Pattern> patterns[] = {
        {{0, 1, 1, 2}, color::MosaicInfo::PATTERN_RGGB},
        {{2, 1, 1, 0}, color::MosaicInfo::PATTERN_BGGR},
        {{1, 0, 2, 1}, color::MosaicInfo::PATTERN_GRBG},
        {{1, 2, 0, 1}, color::MosaicInfo::PATTERN_GBRG},
    };
    for (const auto & [cfa, pattern] : patterns)
    {
        const auto info = photos.readInfo(save([&](Directory & root) { root.bytes(0x828E, cfa); }));
        ASSERT_TRUE(info) << info.error().message;
        EXPECT_EQ(info->sensor.mosaic.pattern, pattern);
    }
}

TEST_F(DngFiles, OtherMosaicsAreUnsupported)
{
    const Bytes x_trans = {1, 1, 0, 1, 1, 2, 1, 1, 2, 1, 1, 0, 2, 0, 1, 0, 2, 1,
                           1, 1, 2, 1, 1, 0, 1, 1, 0, 1, 1, 2, 0, 2, 1, 2, 0, 1};
    const ChangeTags changes[] = {
        [&](Directory & root) { root.shorts(0x828D, {6, 6}).bytes(0x828E, x_trans); },
        [&](Directory & root) { root.shorts(0x828D, {4, 4}).bytes(0x828E, {0, 0, 1, 1, 0, 0, 1, 1, 1, 1, 2, 2, 1, 1, 2, 2}); },
        [&](Directory & root) { root.bytes(0x828E, {0, 1, 2, 1}); },
        [&](Directory & root) { root.shorts(0xC617, {2}); },
    };
    for (const ChangeTags & change : changes)
    {
        SCOPED_TRACE(&change - changes);
        const auto photo = save(change);
        const auto info = photos.readInfo(photo);
        ASSERT_FALSE(info);
        EXPECT_EQ(info.error().code, ErrorCode::Unsupported) << info.error().message;
        const auto data = photos.readSensorData(photo);
        ASSERT_FALSE(data);
        EXPECT_EQ(data.error().code, ErrorCode::Unsupported) << data.error().message;
    }
}

TEST_F(DngFiles, FinishedColoursAreReadWithTheLevelsOfEachColour)
{
    const std::array black{100, 200, 300}, white{10000, 12000, 14000};
    std::vector<uint16_t> colours;
    for (int i = 0; i < RAW_WIDTH * RAW_HEIGHT * 3; ++i)
        colours.push_back(uint16_t(i * 37 % 15000));
    const auto photo = save(makeDng(colours, [&](Directory & root) {
        root.shorts(0x0106, {34892}).shorts(0x0102, {16, 16, 16}).shorts(0x0115, {3}).remove(0x828D).remove(0x828E)
            .longs(0xC61A, {100, 200, 300}).longs(0xC61D, {10000, 12000, 14000});
    }));
    const auto info = photos.readInfo(photo);
    ASSERT_TRUE(info) << info.error().message;
    EXPECT_EQ(info->sensor.mosaic.pattern, color::MosaicInfo::PATTERN_LINEAR);
    ASSERT_EQ(info->sensor.size, (model::Size{60, 44}));
    const auto data = photos.readSensorData(photo);
    ASSERT_TRUE(data) << data.error().message;
    const std::vector<uint16_t> read = toShorts(*data);
    ASSERT_EQ(read.size(), 60u * 44u * 3u);
    for (size_t i = 0; i < read.size(); ++i)
    {
        const size_t colour = i % 3, x = i / 3 % 60 + 4, y = i / 180 + 2;
        const double share = double(colours[(y * RAW_WIDTH + x) * 3 + colour] - black[colour]) / (white[colour] - black[colour]);
        ASSERT_NEAR(read[i], std::clamp(share, 0.0, 1.0) * 65535.0, 1.0) << i;
    }
}

TEST_F(DngFiles, OnlyTheProModeOfSamsungStartsNatural)
{
    const std::vector<uint16_t> colours(size_t(RAW_WIDTH * RAW_HEIGHT * 3), 5000);
    const ChangeTags finished = [](Directory & root) {
        root.shorts(0x0106, {34892}).shorts(0x0102, {16, 16, 16}).shorts(0x0115, {3}).remove(0x828D).remove(0x828E)
            .longs(0xC61A, {100, 100, 100}).longs(0xC61D, {15000, 15000, 15000}).text(0x010F, "samsung").fractions(0xC62A, {0.0});
    };
    const auto read = [&](const ChangeTags & change) {
        return photos.readInfo(save(makeDng(colours, [&](Directory & root) { finished(root); change(root); }))).value().own_profiles;
    };
    const auto natural = read([](Directory &) {});
    ASSERT_EQ(natural.size(), 2u);
    EXPECT_TRUE(natural[0].is_natural);
    EXPECT_FALSE(natural[1].is_natural);

    Bytes gain_table;
    for (const uint32_t value : {1u, 1u})
        put32(gain_table, value);
    gain_table.resize(40);
    put32(gain_table, 1);
    gain_table.resize(64);
    put32(gain_table, 0x3F800000);
    const ChangeTags others[] = {
        [](Directory & root) { root.text(0x010F, "Google"); },
        [](Directory & root) { root.fractions(0xC62A, {3.75}); },
        [](Directory & root) { root.fractions(0xC7A5, {0.5}); },
        [&](Directory & root) { root.bytes(0xCD2D, gain_table, 7); },
    };
    for (const ChangeTags & change : others)
    {
        SCOPED_TRACE(&change - others);
        const auto profiles = read(change);
        ASSERT_EQ(profiles.size(), 2u);
        EXPECT_FALSE(profiles[0].is_natural);
        EXPECT_TRUE(profiles[1].is_natural);
    }

    const auto own_curve = read([](Directory & root) { root.floats(0xC6FC, {0.0f, 0.0f, 0.5f, 0.6f, 1.0f, 1.0f}); });
    ASSERT_EQ(own_curve.size(), 1u);
    EXPECT_FALSE(own_curve[0].is_natural);

    const auto mosaic = photos.readInfo(save([](Directory & root) { root.text(0x010F, "samsung"); })).value().own_profiles;
    ASSERT_EQ(mosaic.size(), 2u);
    EXPECT_FALSE(mosaic[0].is_natural);
}

TEST_F(DngFiles, OneForwardMatrixIsUsedForBothLightSources)
{
    for (uint16_t tag : {0xC714, 0xC715})
    {
        SCOPED_TRACE(tag);
        const auto info = photos.readInfo(save([&](Directory & root) {
            root.fractions(0xC622, SECOND_MATRIX).shorts(0xC65A, {17}).shorts(0xC65B, {21}).fractions(tag, FORWARD_MATRIX);
        }));
        ASSERT_TRUE(info) << info.error().message;
        const color::CameraProfile & profile = info->own_profiles.at(0);
        EXPECT_EQ(profile.calibration_temperatures, (std::vector{2850.0f, 6500.0f}));
        EXPECT_NE(profile.T_ColorMatrices.at(0), profile.T_ColorMatrices.at(1));
        ASSERT_EQ(profile.T_ForwardMatrices.size(), 2u);
        EXPECT_EQ(profile.T_ForwardMatrices[0], profile.T_ForwardMatrices[1]);
    }
}

TEST_F(DngFiles, LightSourcesAreSortedByTemperature)
{
    const auto read = [&](uint32_t first, uint32_t second) {
        return photos.readInfo(save([&](Directory & root) {
            root.fractions(0xC622, SECOND_MATRIX).shorts(0xC65A, {first}).shorts(0xC65B, {second});
        })).value().own_profiles.at(0);
    };
    const auto sorted = read(17, 21), reversed = read(21, 17);
    EXPECT_EQ(sorted.calibration_temperatures, reversed.calibration_temperatures);
    EXPECT_EQ(sorted.T_ColorMatrices[0], reversed.T_ColorMatrices[1]);
    EXPECT_EQ(sorted.T_ColorMatrices[1], reversed.T_ColorMatrices[0]);
}

TEST_F(DngFiles, AHueSatMapForOneLightSourceIsUsedForBoth)
{
    std::vector<float> map;
    for (int i = 0; i < 6 * 2; ++i)
        map.insert(map.end(), {i % 2 ? float(i) : 0.0f, 1.0f, 1.0f});
    const auto change = [&](Directory & root) {
        root.fractions(0xC622, SECOND_MATRIX).shorts(0xC65A, {17}).shorts(0xC65B, {21})
            .longs(0xC6F9, {6, 2, 1}).floats(0xC6FA, map);
    };
    const auto info = photos.readInfo(save(change));
    ASSERT_TRUE(info) << info.error().message;
    const auto & maps = info->own_profiles.at(0).hue_sat_map;
    ASSERT_EQ(maps.size(), 2u);
    for (const color::HueSatMap & result : maps)
    {
        EXPECT_EQ(result.hue_divisions, 6u);
        EXPECT_EQ(result.sat_divisions, 2u);
        ASSERT_EQ(result.deltas.size(), 12u);
        EXPECT_EQ(result.deltas[3].hue_shift, 3.0f);
    }
}

TEST_F(DngFiles, TablesInAnotherEncodingAreUnsupported)
{
    std::vector<float> map;
    for (int i = 0; i < 6 * 2 * 2; ++i)
        map.insert(map.end(), {0.0f, 1.0f, 1.0f});
    const auto photo = save([&](Directory & root) {
        root.longs(0xC725, {6, 2, 2}).floats(0xC726, map).longs(0xC7A4, {1});
    });
    const auto info = photos.readInfo(photo);
    ASSERT_FALSE(info);
    EXPECT_EQ(info.error().code, ErrorCode::Unsupported) << info.error().message;
}

TEST_F(DngFiles, WrongLevelsAreCorrupt)
{
    const auto photo = save([](Directory & root) { root.longs(0xC61D, {200}); });
    const auto info = photos.readInfo(photo);
    ASSERT_FALSE(info);
    EXPECT_EQ(info.error().code, ErrorCode::Corrupt) << info.error().message;
}

TEST_F(DngFiles, AFileWithoutPreviewStillOpens)
{
    const auto photo = save([](Directory & root) { root.remove(0x014A); });
    EXPECT_TRUE(photos.readInfo(photo));
    EXPECT_EQ(photos.readPreview(photo, 0).error().code, ErrorCode::NotFound);
}

TEST_F(DngFiles, AWhitePointIsReadInsteadOfTheNeutral)
{
    const auto info = photos.readInfo(save([](Directory & root) { root.remove(0xC628).fractions(0xC629, {0.4476, 0.4074}, 5); }));
    ASSERT_TRUE(info) << info.error().message;
    ASSERT_TRUE(info->as_shot_neutral);
    const color::ColorTemperature white = color::asShotWhiteBalance(info->as_shot_neutral, info->own_profiles.front());
    EXPECT_NEAR(white.temperature(), 2856.0f, 15.0f);
    EXPECT_NEAR(white.tint(), 0.0f, 1.0f);
}

TEST_F(DngFiles, ANoiseProfileWithoutNoiseOfBlackIsUsed)
{
    const auto info = photos.readInfo(save([](Directory & root) { root.doubles(0xC761, {0.004, 0.0}); }));
    ASSERT_TRUE(info) << info.error().message;
    ASSERT_TRUE(info->noise);
    EXPECT_FLOAT_EQ(info->noise->scale, 0.004f);
    EXPECT_GT(info->noise->offset, 0.0f);
}

TEST_F(DngFiles, WithoutAsShotValueTheNeutralIsEmpty)
{
    const auto info = photos.readInfo(save([](Directory & root) { root.remove(0xC628); }));
    ASSERT_TRUE(info) << info.error().message;
    EXPECT_FALSE(info->as_shot_neutral);
}
