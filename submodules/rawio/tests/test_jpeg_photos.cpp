#include <climits>
#include <memory>
#include <turbojpeg.h>
#include <rawio/jpeg_files.h>
#include <rawio/photo_files.h>
#include <rawio/icc_reader.h>
#include "photo_builder.h"

using model::ErrorCode;

namespace
{
const int WIDTH = 80, HEIGHT = 48;

struct Kind
{
    int pixel_format = TJPF_RGB;
    int samples = TJSAMP_444;
    bool progressive = false;
    std::vector<uint8_t> profile;
};

/// The same colour everywhere.
std::string jpegOf(std::vector<uint8_t> colour, const Kind & kind = {})
{
    Bytes pixels;
    for (int i = 0; i < WIDTH * HEIGHT; ++i)
        pixels.insert(pixels.end(), colour.begin(), colour.end());
    const std::unique_ptr<void, void (*)(void *)> handle(tj3Init(TJINIT_COMPRESS), tj3Destroy);
    tj3Set(handle.get(), TJPARAM_QUALITY, 100);
    tj3Set(handle.get(), TJPARAM_SUBSAMP, kind.samples);
    tj3Set(handle.get(), TJPARAM_PROGRESSIVE, kind.progressive);
    if (!kind.profile.empty())
        tj3SetICCProfile(handle.get(), const_cast<uint8_t *>(kind.profile.data()), kind.profile.size());
    unsigned char * data = nullptr;
    size_t size = 0;
    EXPECT_EQ(tj3Compress8(handle.get(), pixels.data(), WIDTH, 0, HEIGHT, kind.pixel_format, &data, &size), 0)
        << tj3GetErrorStr(handle.get());
    std::string result(reinterpret_cast<const char *>(data), size);
    tj3Free(data);
    return result;
}

std::array<int, 3> firstPixel(const model::Image & image)
{
    return {int(image.pixels.at(0)), int(image.pixels.at(1)), int(image.pixels.at(2))};
}

void expectColour(const model::Result<model::Image> & image, std::array<int, 3> colour)
{
    ASSERT_TRUE(image) << image.error().message;
    for (size_t c = 0; c < 3; ++c)
        EXPECT_NEAR(firstPixel(*image)[c], colour[c], 2) << c;
}

/// The primaries and the curve are those of Display P3 as Apple writes them.
std::vector<uint8_t> displayP3()
{
    std::vector<uint8_t> profile(128);
    const auto put = [&](uint32_t value) {
        for (int shift = 24; shift >= 0; shift -= 8)
            profile.push_back(uint8_t(value >> shift));
    };
    const auto text = [&](std::string_view value) { profile.insert(profile.end(), value.begin(), value.end()); };
    std::ranges::copy(std::string_view("mntrRGB XYZ "), profile.begin() + 12);
    std::ranges::copy(std::string_view("acsp"), profile.begin() + 36);
    const uint32_t values_at = 128 + 4 + 6 * 12;
    put(6);
    for (uint32_t i = 0; i < 3; ++i)
    {
        text(std::array{"rXYZ", "gXYZ", "bXYZ"}[i]);
        put(values_at + i * 20);
        put(20);
        text(std::array{"rTRC", "gTRC", "bTRC"}[i]);
        put(values_at + 60);
        put(32);
    }
    for (const auto & colour : {std::array{0x83DFu, 0x3DBFu, 0xFFFFFFBBu}, {0x4ABFu, 0xB137u, 0x0AB9u}, {0x2838u, 0x110Bu, 0xC8B9u}})
    {
        text("XYZ ");
        put(0);
        for (const uint32_t value : colour)
            put(value);
    }
    text("para");
    put(0);
    put(3u << 16);
    for (const uint32_t value : {0x26666u, 0xF2A7u, 0x0D59u, 0x13D0u, 0x0A5Bu})
        put(value);
    return profile;
}

class JpegPhotos : public testing::Test
{
protected:
    model::Result<model::Image> pictureOf(const std::string & jpeg, int32_t width = INT_MAX)
    {
        return photos.readPreview({folder.write("a.jpg", jpeg)}, width);
    }

    TemporaryFolder folder;
    rawio::PhotoFiles photos{fromDisk()};
};
}

TEST_F(JpegPhotos, TheDataOfAnotherCameraIsRead)
{
    using namespace std::chrono;
    model::JpegOptions options;
    options.metadata.emplace();
    options.metadata->make = "Canon";
    options.metadata->model = "Canon EOS 77D";
    options.metadata->lens = "EF-S18-55mm f/4-5.6 IS STM";
    options.metadata->capture_time = {local_days(2024y / February / 29) + 23h, 60min};
    options.metadata->iso = 102400;
    options.metadata->shutter_seconds = 0.004;
    options.metadata->aperture = 5.6;
    options.metadata->focal_length = 18.0;
    ASSERT_TRUE(rawio::JpegFiles(toDisk()).writeJpeg(testImage(WIDTH, HEIGHT), folder.path / "a.JPG", options));
    const auto info = photos.readInfo({folder.path / "a.JPG"});
    ASSERT_TRUE(info) << info.error().message;
    EXPECT_TRUE(info->is_finished);
    EXPECT_EQ(info->sensor.size, (model::Size{WIDTH, HEIGHT}));
    EXPECT_EQ(info->metadata.lens, options.metadata->lens);
    EXPECT_EQ(info->metadata.capture_time, options.metadata->capture_time);
    EXPECT_EQ(info->metadata.iso, 102400);
    EXPECT_NEAR(info->metadata.shutter_seconds.value(), 0.004, 1e-6);
    EXPECT_NEAR(info->metadata.aperture.value(), 5.6, 1e-6);
    EXPECT_NEAR(info->metadata.focal_length.value(), 18.0, 1e-6);
    EXPECT_FALSE(photos.readSensorData({folder.path / "a.JPG"}));
}

TEST_F(JpegPhotos, EveryKindIsShown)
{
    expectColour(pictureOf(jpegOf({200, 100, 50})), {200, 100, 50});
    expectColour(pictureOf(jpegOf({200, 100, 50}, {.progressive = true})), {200, 100, 50});
    expectColour(pictureOf(jpegOf({90}, {.pixel_format = TJPF_GRAY, .samples = TJSAMP_GRAY})), {90, 90, 90});
    expectColour(pictureOf(jpegOf({200, 100, 50, 255}, {.pixel_format = TJPF_CMYK})), {200, 100, 50});
    expectColour(pictureOf(jpegOf({200, 100, 50, 128}, {.pixel_format = TJPF_CMYK})), {100, 50, 25});
    EXPECT_EQ(pictureOf(jpegOf({200, 100, 50}), WIDTH / 2 - 1)->size, (model::Size{WIDTH / 2, HEIGHT / 2}));
}

TEST_F(JpegPhotos, TheColourProfileIsUsed)
{
    expectColour(pictureOf(jpegOf({200, 100, 50}, {.profile = displayP3()})), {214, 95, 32});
    expectColour(pictureOf(jpegOf({128, 128, 128}, {.profile = displayP3()})), {128, 128, 128});
    expectColour(pictureOf(jpegOf({200, 100, 50}, {.profile = Bytes(500, 7)})), {200, 100, 50});
    model::Image image{{1, 1}, model::OutputFormat::Rgb8, {std::byte(150), std::byte(100), std::byte(50)}};
    rawio::convertToSrgb(image, rawio::adobeRgb());
    EXPECT_NEAR(firstPixel(image)[0], 167, 2);
    EXPECT_NEAR(firstPixel(image)[1], 100, 2);
    EXPECT_NEAR(firstPixel(image)[2], 45, 3);
    const std::vector<uint8_t> profile = displayP3();
    for (size_t size = 0; size < profile.size(); ++size)
        EXPECT_FALSE(rawio::parseRgbProfile(std::span(profile).first(size))) << size;
}

TEST_F(JpegPhotos, DamagedFilesAreShownInPartOrRefused)
{
    const std::string good = jpegOf({200, 100, 50}, {.progressive = true});
    for (size_t size = 0; size < good.size(); size += 7)
    {
        const model::PhotoId photo{folder.write("a.jpg", good.substr(0, size))};
        const auto info = photos.readInfo(photo);
        EXPECT_TRUE(info || info.error().code == ErrorCode::Corrupt) << size;
        const auto image = photos.readPreview(photo, INT_MAX);
        EXPECT_TRUE(image || image.error().code == ErrorCode::Corrupt) << size;
    }
    std::string huge = jpegOf({200, 100, 50});
    const size_t frame = huge.find("\xFF\xC0");
    huge.replace(frame + 5, 4, "\xFF\xFF\xFF\xFF");
    EXPECT_FALSE(pictureOf(huge));
}
