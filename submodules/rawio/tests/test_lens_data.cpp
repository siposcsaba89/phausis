#include <bit>
#include <rawio/lens_list.h>
#include <rawio/photo_files.h>
#include "photo_builder.h"

namespace
{
const Eigen::Vector2i SENSOR(6000, 4000);
const double UNIT = 2000.0 * 1.0003; /// half of the short side for the crop factor of the camera

model::LensInfo shipped(const std::string & lens, double focal_length, const std::string & camera = "Canon EOS 77D",
    std::optional<double> aperture = {})
{
    static const rawio::LensList list(SHIPPED_LENSES);
    model::Metadata metadata;
    metadata.make = "Canon";
    metadata.model = camera;
    metadata.lens = lens;
    metadata.focal_length = focal_length;
    metadata.aperture = aperture;
    return list.find(metadata, SENSOR);
}

void putNumber(Bytes & out, double value)
{
    const uint64_t bits = std::bit_cast<uint64_t>(value);
    for (int i = 7; i >= 0; --i)
        out.push_back(uint8_t(bits >> (8 * i)));
}

void putBig32(Bytes & out, uint32_t value)
{
    for (int i = 3; i >= 0; --i)
        out.push_back(uint8_t(value >> (8 * i)));
}
}

TEST(LensData, TheShippedListKnowsTheFringesOfAZoomBetweenItsSettings)
{
    const model::LensInfo at_18 = shipped("EF-S18-55mm f/4-5.6 IS STM", 18.0);
    ASSERT_TRUE(at_18.fringes);
    EXPECT_EQ(at_18.fringes_source, model::LensDataSource::LensList);
    EXPECT_NEAR(at_18.fringes->unit, UNIT, 2.0);
    EXPECT_DOUBLE_EQ(at_18.fringes->red.at(1.0), 1.0004571);
    EXPECT_DOUBLE_EQ(at_18.fringes->blue.at(0.5), 1.0000234);
    const model::LensInfo between = shipped("EF-S18-55mm f/4-5.6 IS STM", 19.5);
    ASSERT_TRUE(between.fringes);
    EXPECT_NEAR(between.fringes->red.at(1.0), (1.0004571 + 1.0004275) / 2.0, 1e-9);
}

TEST(LensData, ALensMeasuredOnALargerSensorHasALargerUnit)
{
    const model::LensInfo info = shipped("EF50mm f/1.8 STM", 50.0);
    ASSERT_TRUE(info.fringes);
    EXPECT_NEAR(info.fringes->unit, UNIT * 1.613, 4.0);
}

TEST(LensData, TheLightInTheCornersDependsOnFocalLengthAndAperture)
{
    const auto light = [](double focal_length, std::optional<double> aperture) {
        return shipped("EF-S18-135mm f/3.5-5.6 IS STM", focal_length, "Canon EOS 77D", aperture).vignetting;
    };
    const auto known = light(18.0, 3.5);
    ASSERT_TRUE(known);
    EXPECT_NEAR(known->unit, std::hypot(3000.0, 2000.0), 2.0);
    EXPECT_NEAR(known->light.at(1.0), 0.3849, 1e-9);
    const auto between = light(20.0, 3.7);
    ASSERT_TRUE(between);
    EXPECT_NEAR(between->light.at(1.0), 0.4523398939, 1e-8) << "calculated by a second program";
    EXPECT_NEAR(light(60.0, 8.0)->light.at(1.0), 0.8895829459, 1e-8);
    EXPECT_FALSE(light(18.0, {}));
    EXPECT_FALSE(shipped("EF-S18-55mm f/4-5.6 IS STM", 18.0, "Canon EOS 77D", 4.0).vignetting);
}

TEST(LensData, NothingIsKnownAboutOtherLensesAndCameras)
{
    EXPECT_FALSE(shipped("EF70-300mm f/4-5.6 IS II USM", 300.0).fringes);
    EXPECT_FALSE(shipped("EF70-300mm f/4-5.6 IS II USM", 300.0).distortion);
    EXPECT_FALSE(shipped("", 50.0).fringes);
    EXPECT_FALSE(shipped("EF50mm f/1.8 STM", 50.0, "Unknown").fringes);
}

TEST(LensData, ANameThatManyLensesShareFindsNothing)
{
    model::Metadata metadata;
    metadata.make = "NIKON CORPORATION";
    metadata.model = "NIKON D850";
    metadata.focal_length = 35.0;
    metadata.aperture = 9.0;
    const auto find = [&](const char * lens) {
        metadata.lens = lens;
        return rawio::LensList(SHIPPED_LENSES).find(metadata, SENSOR).distortion.has_value();
    };
    EXPECT_FALSE(find("35mm f/1.4"));
    EXPECT_TRUE(find("Nikkor Z 35mm f/1.4"));
}

TEST(LensData, DamagedFilesAreLeftOut)
{
    TemporaryFolder folder;
    const std::string cut = "<lensdatabase><camera><maker>A</maker><model>B</model><cropfactor>1</cropfactor></camera>"
        "<lens><maker>A</maker><model>C</model><cropfactor>1</cropfactor><calibration><tca model=\"linear\" focal=\"5\" kr=";
    folder.write("cut.xml", Bytes(cut.begin(), cut.end()));
    model::Metadata metadata;
    metadata.make = "A";
    metadata.model = "B";
    metadata.lens = "C";
    EXPECT_FALSE(rawio::LensList(folder.path).find(metadata, SENSOR).fringes);
}

TEST(LensData, TheOpcodesOfADngAreUsed)
{
    Bytes opcodes;
    putBig32(opcodes, 2);
    putBig32(opcodes, 1); // WarpRectilinear
    putBig32(opcodes, 0x01030000);
    putBig32(opcodes, 1);
    putBig32(opcodes, 4 + 3 * 6 * 8 + 2 * 8);
    putBig32(opcodes, 3);
    for (const double scale : {1.001, 1.0, 0.999})
        for (const double term : {scale * 0.98, scale * 0.02, 0.0, 0.0, 0.0, 0.0})
            putNumber(opcodes, term);
    putNumber(opcodes, 0.5);
    putNumber(opcodes, 0.5);
    putBig32(opcodes, 3); // FixVignetteRadial
    putBig32(opcodes, 0x01030000);
    putBig32(opcodes, 1);
    putBig32(opcodes, 7 * 8);
    for (const double value : {0.6, 0.3, 0.0, 0.0, 0.1, 0.5, 0.5})
        putNumber(opcodes, value);
    TemporaryFolder folder;
    const model::PhotoId photo{folder.write("a.dng", makeDng(testSamples(), [&](Directory & root) {
        root.bytes(0xC74E, opcodes, 7);
    }))};
    const auto info = rawio::PhotoFiles(fromDisk()).readInfo(photo);
    ASSERT_TRUE(info) << info.error().message;
    ASSERT_TRUE(info->lens.fringes);
    EXPECT_EQ(info->lens.fringes_source, model::LensDataSource::File);
    EXPECT_NEAR(info->lens.fringes->unit, std::hypot(30.0, 22.0), 1e-6);
    EXPECT_NEAR(info->lens.fringes->red.at(0.7), 1.001, 1e-6);
    EXPECT_NEAR(info->lens.fringes->blue.at(0.7), 0.999, 1e-6);
    ASSERT_TRUE(info->lens.distortion);
    ASSERT_TRUE(info->lens.vignetting);
    EXPECT_NEAR(info->lens.vignetting->unit, std::hypot(30.0, 22.0), 1e-6);
    EXPECT_NEAR(info->lens.vignetting->light.at(1.0), 0.5, 1e-3);
    EXPECT_NEAR(info->lens.vignetting->light.at(0.5), 1.0 / (1.0 + 0.6 / 4 + 0.3 / 16 + 0.1 / 1024), 1e-3);
}

TEST(LensData, TheShippedListKnowsTheSizeOfAPixel)
{
    const rawio::LensList list(SHIPPED_LENSES);
    const auto pitch = [&](const std::string & make, const std::string & model, int width, int height) {
        model::Metadata metadata;
        metadata.make = make;
        metadata.model = model;
        return list.pixelPitch(metadata, {width, height});
    };
    EXPECT_EQ(pitch("Canon", "Canon EOS 77D", 6000, 4000), 3.72f);
    EXPECT_NEAR(pitch("NIKON CORPORATION", "NIKON D750", 6016, 4016).value(), 5.95f, 0.05f);
    EXPECT_FALSE(pitch("OLYMPUS CORPORATION", "E-M5MarkII", 10368, 7776));
    EXPECT_FALSE(pitch("Canon", "Unknown", 6000, 4000));
}
