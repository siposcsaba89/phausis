#include <cmath>
#include <rawio/photo_files.h>
#include "photo_builder.h"

using model::ErrorCode;

namespace
{
class NativeFiles : public testing::Test
{
protected:
    model::PhotoId save(const char * name, const Bytes & data) { return {folder.write(name, data)}; }

    TemporaryFolder folder;
    rawio::PhotoFiles photos{fromDisk()};
};

void expectSize(const model::Result<model::Image> & image, model::Size size)
{
    ASSERT_TRUE(image) << image.error().message;
    EXPECT_EQ(image->size, size);
    EXPECT_EQ(image->format, model::OutputFormat::Rgb8);
    EXPECT_EQ(image->pixels.size(), size_t(size.width) * size.height * 3);
}

void expectArea(const color::Rect2i & area, int x, int y, int width, int height)
{
    EXPECT_EQ(area.x, x);
    EXPECT_EQ(area.y, y);
    EXPECT_EQ(area.w, width);
    EXPECT_EQ(area.h, height);
}
}

TEST_F(NativeFiles, Cr2IsReadCompletely)
{
    const auto samples = testSamples();
    const auto photo = save("a.CR2", makeCr2(samples));
    const auto info = photos.readInfo(photo);
    ASSERT_TRUE(info) << info.error().message;
    EXPECT_EQ(info->metadata.make, "Canon");
    EXPECT_EQ(info->metadata.model, "Canon EOS 77D");
    EXPECT_EQ(info->metadata.lens, "EF-S18-55mm f/4-5.6");
    EXPECT_EQ(info->metadata.picture_style, "Neutral");
    EXPECT_EQ(info->orientation, color::Orientation::Rotate90);
    EXPECT_EQ(info->sensor.size, (model::Size{RAW_WIDTH, RAW_HEIGHT}));
    EXPECT_EQ(info->sensor.mosaic.data_format, color::SampleType::UInt16);
    EXPECT_EQ(info->sensor.mosaic.pattern, color::MosaicInfo::PATTERN_GRBG);
    expectArea(info->sensor.linearization.active_area, 5, 2, 56, 44);
    EXPECT_EQ(info->sensor.linearization.black_level, 511.5f);
    EXPECT_EQ(info->sensor.linearization.black_offsets.pattern, (std::vector{0.5f, -0.5f, 0.5f, -0.5f})) << "from the corner of the active area";
    EXPECT_EQ(info->sensor.linearization.white_level, 14000.0f);
    ASSERT_TRUE(info->as_shot_neutral);
    EXPECT_FLOAT_EQ(info->as_shot_neutral->x(), 0.5f);
    EXPECT_FLOAT_EQ(info->as_shot_neutral->z(), 1.0f / 1.5f);
    EXPECT_EQ(info->gain, 1.0f);
    EXPECT_EQ(info->shadow_scale, 1.0f);
    EXPECT_TRUE(info->own_profile_is_approximate);
    ASSERT_EQ(info->own_profiles.size(), 1u);
    EXPECT_EQ(info->own_profiles[0].T_ColorMatrices.size(), 2u);
    EXPECT_EQ(info->own_profiles[0].calibration_temperatures, (std::vector{3200.0f, 7000.0f}));

    const auto data = photos.readSensorData(photo);
    ASSERT_TRUE(data) << data.error().message;
    EXPECT_EQ(toShorts(*data), samples);
}

TEST_F(NativeFiles, ArwIsReadInEveryKind)
{
    auto samples = testSamples();
    for (ArwKind kind : {ArwKind::Uncompressed, ArwKind::LosslessTiles, ArwKind::Compressed})
    {
        SCOPED_TRACE(int(kind));
        const auto photo = save("a.ARW", makeArw(samples, kind));
        const auto info = photos.readInfo(photo);
        ASSERT_TRUE(info) << info.error().message;
        EXPECT_EQ(info->metadata.make, "SONY");
        EXPECT_EQ(info->metadata.model, "ILCE-7M3");
        EXPECT_EQ(info->metadata.lens, "FE 35mm F1.8");
        EXPECT_EQ(info->metadata.picture_style, "Standard");
        EXPECT_EQ(info->orientation, color::Orientation::Rotate270);
        EXPECT_EQ(info->sensor.mosaic.pattern, color::MosaicInfo::PATTERN_GRBG);
        expectArea(info->sensor.linearization.active_area, 3, 2, 56, 40);
        EXPECT_EQ(info->sensor.linearization.black_level, 512.0f);
        EXPECT_EQ(info->sensor.linearization.white_level, 15360.0f);
        const auto data = photos.readSensorData(photo);
        ASSERT_TRUE(data) << data.error().message;
        if (kind == ArwKind::Compressed)
            for (size_t i = 0; i < samples.size(); ++i)
                samples[i] = uint16_t(2 * (100 + i / 32 * 2 + i % 2));
        EXPECT_EQ(toShorts(*data), samples);
        expectSize(photos.readPreview(photo, 0), {40, 30});
    }
}

TEST_F(NativeFiles, OrfIsReadCompletely)
{
    std::vector<uint16_t> samples = testSamples(300, 700);
    const auto photo = save("a.ORF", makeOrf(samples));
    const auto info = photos.readInfo(photo);
    ASSERT_TRUE(info) << info.error().message;
    EXPECT_EQ(info->metadata.model, "E-M1MarkII");
    EXPECT_EQ(info->metadata.lens, "M.ZUIKO 12-40mm F2.8");
    EXPECT_EQ(info->metadata.picture_style, "Natural");
    EXPECT_EQ(info->sensor.mosaic.pattern, color::MosaicInfo::PATTERN_RGGB);
    expectArea(info->sensor.linearization.active_area, 4, 2, 56, 42);
    EXPECT_EQ(info->sensor.linearization.white_level, 4095.0f);
    const auto data = photos.readSensorData(photo);
    ASSERT_TRUE(data) << data.error().message;
    EXPECT_EQ(toShorts(*data), samples);
    expectSize(photos.readPreview(photo, 0), {40, 30});
}

TEST_F(NativeFiles, NefIsReadInEveryKind)
{
    const auto samples = testSamples();
    for (NefKind kind : {NefKind::Compressed, NefKind::Packed, NefKind::Words})
    {
        SCOPED_TRACE(int(kind));
        const auto photo = save("a.NEF", makeNef(samples, kind));
        const auto info = photos.readInfo(photo);
        ASSERT_TRUE(info) << info.error().message;
        EXPECT_EQ(info->metadata.model, "NIKON D750");
        EXPECT_EQ(info->metadata.lens, "18-55mm f/3.5-5.6");
        EXPECT_EQ(info->metadata.picture_style, "Vivid");
        EXPECT_EQ(info->orientation, color::Orientation::Rotate270);
        EXPECT_EQ(info->sensor.mosaic.pattern, color::MosaicInfo::PATTERN_RGGB);
        expectArea(info->sensor.linearization.active_area, 4, 2, 56, 42);
        EXPECT_EQ(info->sensor.linearization.black_level, 600.0f);
        EXPECT_EQ(info->sensor.linearization.white_level, 16383.0f);
        ASSERT_TRUE(info->as_shot_neutral);
        EXPECT_FLOAT_EQ(info->as_shot_neutral->x(), 0.5f);
        EXPECT_FLOAT_EQ(info->as_shot_neutral->z(), 1.0f / 1.5f);
        const auto data = photos.readSensorData(photo);
        ASSERT_TRUE(data) << data.error().message;
        EXPECT_EQ(toShorts(*data), samples);
        expectSize(photos.readPreview(photo, 0), {40, 30});
    }
}

TEST_F(NativeFiles, NefThatCannotBeShownRightIsUnsupported)
{
    const auto message = [&](const Bytes & file) {
        const auto info = photos.readInfo(save("a.NEF", file));
        EXPECT_EQ(info.error().code, ErrorCode::Unsupported);
        return info.error().message;
    };
    EXPECT_NE(message(makeNef(testSamples(), NefKind::Compressed, "NIKON Z 8", 13)).find("High Efficiency"), std::string::npos);
}

TEST_F(NativeFiles, TheColoursFittedToPicturesOfCanonAreApproximate)
{
    const auto info = photos.readInfo(save("a.CR2", makeCr2(testSamples())));
    ASSERT_TRUE(info) << info.error().message;
    EXPECT_TRUE(info->colours_are_approximate);
    EXPECT_EQ(info->own_profiles[0].name, "Built-in (approximate)");
}

TEST_F(NativeFiles, ThePresetsOfTheCameraHaveTheirTemperatures)
{
    const auto info = photos.readInfo(save("a.CR2", makeCr2(testSamples())));
    ASSERT_TRUE(info) << info.error().message;
    const Eigen::Vector3f tungsten(1024.0f / 1500.0f, 1.0f, 1024.0f / 2400.0f), shade(1024.0f / 2300.0f, 1.0f, 1024.0f / 1300.0f);
    EXPECT_NEAR(color::asShotWhiteBalance(tungsten, info->own_profiles[0]).temperature(), 3200.0f, 10.0f);
    EXPECT_NEAR(color::asShotWhiteBalance(shade, info->own_profiles[0]).temperature(), 7000.0f, 10.0f);
}

TEST_F(NativeFiles, AnUnknownCameraGetsTheUsualColoursOfItsMaker)
{
    const auto known = photos.readInfo(save("a.NEF", makeNef(testSamples(), NefKind::Compressed)));
    const auto unknown = photos.readInfo(save("b.NEF", makeNef(testSamples(), NefKind::Compressed, "NIKON X1")));
    ASSERT_TRUE(known);
    ASSERT_TRUE(unknown) << unknown.error().message;
    EXPECT_FALSE(known->colours_are_approximate);
    EXPECT_EQ(known->own_profiles[0].name, "Built-in");
    EXPECT_TRUE(unknown->colours_are_approximate);
    EXPECT_EQ(unknown->own_profiles[0].name, "Built-in (approximate)");
    EXPECT_TRUE(unknown->own_profiles[0].T_ForwardMatrices[0].isApprox(known->own_profiles[0].T_ForwardMatrices[0], 0.3f));
}

TEST_F(NativeFiles, EveryFormatGivesTimeAndExposure)
{
    using namespace std::chrono;
    for (const auto & photo : {save("a.CR2", makeCr2(testSamples())), save("a.ORF", makeOrf(testSamples(300, 700))),
             save("a.ARW", makeArw(testSamples(), ArwKind::Uncompressed)), save("a.dng", makeDng(testSamples())),
             save("a.NEF", makeNef(testSamples(), NefKind::Compressed)), save("a.PEF", makePef(testSamples())),
             save("a.RAF", makeRaf(testSamples()))})
    {
        SCOPED_TRACE(photo.path.extension().string());
        const auto info = photos.readInfo(photo);
        ASSERT_TRUE(info) << info.error().message;
        const model::Metadata & metadata = info->metadata;
        ASSERT_TRUE(metadata.capture_time);
        EXPECT_EQ(metadata.capture_time->local, local_days(2024y / February / 29) + 23h + 58min + 7s);
        EXPECT_EQ(metadata.capture_time->utc_offset, -210min);
        EXPECT_EQ(metadata.iso, 6400);
        EXPECT_DOUBLE_EQ(metadata.shutter_seconds.value_or(0), 0.004);
        EXPECT_DOUBLE_EQ(metadata.aperture.value_or(0), 5.6);
        EXPECT_DOUBLE_EQ(metadata.focal_length.value_or(0), 18.0);
    }
}

TEST_F(NativeFiles, RafIsReadWithBothMosaics)
{
    const auto photo = save("a.RAF", makeRaf(testSamples()));
    const auto info = photos.readInfo(photo);
    ASSERT_TRUE(info) << info.error().message;
    EXPECT_EQ(info->metadata.lens, "XF35mmF2 R WR");
    EXPECT_EQ(info->orientation, color::Orientation::Rotate90);
    EXPECT_EQ(info->sensor.mosaic.pattern, color::MosaicInfo::PATTERN_GRBG);
    expectArea(info->sensor.linearization.active_area, 3, 2, 56, 42);
    EXPECT_FLOAT_EQ(info->own_profiles[0].total_baseline_exposure, 1.0f);
    EXPECT_FLOAT_EQ(info->as_shot_neutral->x(), 0.5f);
    const auto samples = photos.readSensorData(photo);
    ASSERT_TRUE(samples) << samples.error().message;
    EXPECT_EQ(std::memcmp(samples->data(), testSamples().data(), samples->size()), 0);

    const auto xtrans = save("b.RAF", makeRaf(testSamples(), true));
    const auto xtrans_info = photos.readInfo(xtrans);
    ASSERT_TRUE(xtrans_info) << xtrans_info.error().message;
    EXPECT_EQ(xtrans_info->sensor.mosaic.pattern, color::MosaicInfo::PATTERN_XTRANS);
    EXPECT_TRUE(photos.readSensorData(xtrans));
    expectSize(photos.readPreview(xtrans, 0), {40, 30});
}

TEST_F(NativeFiles, ExposureThatMakesNoSenseIsLeftOut)
{
    Cr2Changes changes;
    changes.exif = [](Directory & exif) {
        exif.text(0x9003, "2023:02:29 10:00:00").text(0x9011, "+99:00").shorts(0x8827, {0})
            .longs(0x829A, {5}).bytes(0x829D, Bytes(8), 5).fractions(0x920A, {0.0}, 5);
    };
    auto info = photos.readInfo(save("a.CR2", makeCr2(testSamples(), changes)));
    ASSERT_TRUE(info) << info.error().message;
    EXPECT_FALSE(info->metadata.capture_time);
    EXPECT_FALSE(info->metadata.iso);
    EXPECT_FALSE(info->metadata.shutter_seconds);
    EXPECT_FALSE(info->metadata.aperture);
    EXPECT_FALSE(info->metadata.focal_length);

    changes.exif = [](Directory & exif) { exif.text(0x9011, "+99:00").shorts(0x8827, {65535}).longs(0x8832, {102400}); };
    info = photos.readInfo(save("b.CR2", makeCr2(testSamples(), changes)));
    ASSERT_TRUE(info) << info.error().message;
    ASSERT_TRUE(info->metadata.capture_time);
    EXPECT_FALSE(info->metadata.capture_time->utc_offset);
    EXPECT_EQ(info->metadata.iso, 102400);
}

TEST_F(NativeFiles, ThePreviewFitsTheWantedWidth)
{
    const auto photo = save("a.CR2", makeCr2(testSamples()));
    expectSize(photos.readPreview(photo, 0), {24, 16});
    expectSize(photos.readPreview(photo, 23), {24, 16});
    expectSize(photos.readPreview(photo, 24), {48, 32});
    expectSize(photos.readPreview(photo, 1000), {48, 32});
    const auto thumbnail = photos.readThumbnail(photo.path, true);
    ASSERT_TRUE(thumbnail) << thumbnail.error().message;
    EXPECT_EQ(thumbnail->orientation, color::Orientation::Rotate90);
}

TEST_F(NativeFiles, UnknownDescriptionsStayEmpty)
{
    Cr2Changes changes;
    changes.notes = [](Directory & notes) { notes.shorts(0x00A0, std::vector<uint32_t>(14, 0x21)); };
    changes.exif = [](Directory & exif) { exif.remove(0xA434); };
    auto info = photos.readInfo(save("a.CR2", makeCr2(testSamples(), changes)));
    ASSERT_TRUE(info) << info.error().message;
    EXPECT_FALSE(info->metadata.picture_style);
    EXPECT_EQ(info->metadata.lens, "");

    changes.notes = [](Directory & notes) { notes.shorts(0x00A0, {1, 2, 3}).text(0x0095, "EF50mm f/1.8"); };
    info = photos.readInfo(save("b.CR2", makeCr2(testSamples(), changes)));
    ASSERT_TRUE(info) << info.error().message;
    EXPECT_FALSE(info->metadata.picture_style);
    EXPECT_EQ(info->metadata.lens, "EF50mm f/1.8");

    info = photos.readInfo(save("a.ARW", makeArw(testSamples(), ArwKind::Uncompressed, "")));
    ASSERT_TRUE(info) << info.error().message;
    EXPECT_FALSE(info->metadata.picture_style);
    info = photos.readInfo(save("a.ORF", makeOrf(testSamples(300, 700), 99)));
    ASSERT_TRUE(info) << info.error().message;
    EXPECT_FALSE(info->metadata.picture_style);
}

TEST_F(NativeFiles, TheSettingsForThePictureOfTheCameraAreRead)
{
    using enum model::PreviewColours;
    struct Expected
    {
        model::PhotoId photo;
        std::optional<bool> tone_adjusted, has_filter;
        std::optional<model::PreviewColours> colours;
    };
    const auto canon = [&](const char * name, const ChangeTags & notes) {
        Cr2Changes changes;
        changes.notes = notes;
        return save(name, makeCr2(testSamples(), changes));
    };
    const Expected photos_of_cameras[] = {
        {save("a.ARW", makeArw(testSamples(), ArwKind::Uncompressed)), true, false, AdobeRgb},
        {save("a.ORF", makeOrf(testSamples(300, 700))), false, false, Srgb},
        {save("a.NEF", makeNef(testSamples(), NefKind::Compressed)), true, {}, AdobeRgb},
        {save("a.PEF", makePef(testSamples())), false, {}, AdobeRgb},
        {canon("off.CR2", [](Directory & notes) { notes.longs(0x4018, {20, 0, 3, 0, 0}).shorts(0x00B4, {1}); }), false, {}, Srgb},
        {canon("on.CR2", [](Directory & notes) { notes.longs(0x4018, {20, 0, 3, 1, 0}).shorts(0x00B4, {2}); }), true, {}, AdobeRgb},
        {canon("short.CR2", [](Directory & notes) { notes.longs(0x4018, {12, 0, 3}).shorts(0x00B4, {65535}); }), {}, {}, {}},
        {canon("without.CR2", [](Directory &) {}), {}, {}, {}}};
    for (const Expected & expected : photos_of_cameras)
    {
        SCOPED_TRACE(expected.photo.path.filename().string());
        const auto info = photos.readInfo(expected.photo);
        ASSERT_TRUE(info) << info.error().message;
        EXPECT_TRUE(info->has_camera_previews);
        EXPECT_EQ(info->metadata.tone_adjusted, expected.tone_adjusted);
        EXPECT_EQ(info->metadata.has_creative_filter, expected.has_filter);
        EXPECT_EQ(info->preview_colours, expected.colours);
    }
}

TEST_F(NativeFiles, AnUnknownCanonLayoutIsUnsupported)
{
    Cr2Changes changes;
    changes.notes = [](Directory & notes) { notes.shorts(0x4001, std::vector<uint32_t>(1700, 1024)); };
    const auto photo = save("a.CR2", makeCr2(testSamples(), changes));
    EXPECT_EQ(photos.readInfo(photo).error().code, ErrorCode::Unsupported);
    EXPECT_EQ(photos.readSensorData(photo).error().code, ErrorCode::Unsupported);
}

TEST_F(NativeFiles, EachColourFilterLayoutOfCr2FitsTheCrop)
{
    using color::MosaicInfo;
    const auto patterns = {MosaicInfo::PATTERN_GRBG, MosaicInfo::PATTERN_GBRG, MosaicInfo::PATTERN_BGGR, MosaicInfo::PATTERN_RGGB};
    uint32_t layout = 1;
    for (const auto pattern : patterns)
    {
        SCOPED_TRACE(layout);
        Cr2Changes changes;
        changes.raw = [&](Directory & raw) { raw.shorts(0xC5E0, {layout}); };
        const auto info = photos.readInfo(save("a.CR2", makeCr2(testSamples(), changes)));
        ASSERT_TRUE(info) << info.error().message;
        EXPECT_EQ(info->sensor.mosaic.pattern, pattern);
        ++layout;
    }
}

TEST_F(NativeFiles, ColourDataOfOtherCanonCamerasIsRead)
{
    struct Generation
    {
        const char * model;
        uint32_t count, version, as_shot, black, white;
        float white_level;
    };
    const Generation generations[] = {
        {"Canon EOS 5D Mark II", 1250, 6, 63, 231, 720, 15000.0f},
        {"Canon EOS 7D Mark II", 1506, 11, 63, 276, 733, 15000.0f},
        {"Canon EOS 2000D", 1353, 14, 63, 326, 561, 15000.0f},
        {"Canon EOS 40D", 692, 2, 63, 231, 0, 16224.0f},
        {"Canon EOS M10", 2560, 0xFFFD, 71, 264, 0, 16383.0f},
        {"Canon EOS M100", 2560, 0xFFFC, 71, 333, 1386, 15000.0f},
    };
    for (const Generation & generation : generations)
    {
        SCOPED_TRACE(generation.model);
        std::vector<uint32_t> colours(generation.count);
        colours[0] = generation.version;
        std::ranges::copy(std::array{2048u, 1024u, 1024u, 1536u}, colours.begin() + generation.as_shot);
        std::fill_n(colours.begin() + generation.black, 4, 600u);
        if (generation.white)
            colours[generation.white] = 15000;
        Cr2Changes changes;
        changes.model = generation.model;
        changes.notes = [&](Directory & notes) {
            Bytes words;
            for (const uint32_t word : colours)
                put16(words, word);
            if (generation.version > 0xFF00)
                notes.bytes(0x4001, words);
            else
                notes.shorts(0x4001, colours);
        };
        auto info = photos.readInfo(save("a.CR2", makeCr2(testSamples(), changes)));
        ASSERT_TRUE(info) << info.error().message;
        ASSERT_TRUE(info->as_shot_neutral);
        EXPECT_FLOAT_EQ(info->as_shot_neutral->x(), 0.5f);
        EXPECT_FLOAT_EQ(info->as_shot_neutral->z(), 1.0f / 1.5f);
        EXPECT_EQ(info->sensor.linearization.black_level, 600.0f);
        EXPECT_EQ(info->sensor.linearization.white_level, generation.white_level);

        changes.model = "Canon PowerShot of tomorrow";
        info = photos.readInfo(save("b.CR2", makeCr2(testSamples(), changes)));
        ASSERT_TRUE(info) << info.error().message;
        EXPECT_TRUE(info->colours_are_approximate);
    }
}

TEST_F(NativeFiles, StripsThatDoNotCoverTheSensorAreRejected)
{
    Cr2Changes changes;
    changes.raw = [](Directory & raw) { raw.longs(0xC640, {0xFFFFFFFF, 10, 74}); };
    const auto photo = save("a.CR2", makeCr2(testSamples(), changes));
    EXPECT_EQ(photos.readSensorData(photo).error().code, ErrorCode::Corrupt);
}

TEST_F(NativeFiles, AnyFileNameWorks)
{
    const auto photo = save(reinterpret_cast<const char *>(u8"x.CR2"), makeCr2(testSamples()));
    const fs::path other = folder.path / fs::path(u8"\u6771\u4EAC \u0151.CR2");
    fs::rename(photo.path, other);
    EXPECT_TRUE(photos.readInfo({other}));
    EXPECT_TRUE(photos.readSensorData({other}));
    fs::path missing = other;
    missing += ".gone";
    const auto error = photos.readInfo({missing}).error();
    EXPECT_EQ(error.code, ErrorCode::NotFound);
    EXPECT_NE(error.message.find(reinterpret_cast<const char *>(u8"\u6771\u4EAC \u0151.CR2.gone")), std::string::npos);
}
