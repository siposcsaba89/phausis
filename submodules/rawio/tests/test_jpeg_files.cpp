#include <rawio/icc_reader.h>
#include <rawio/jpeg_files.h>
#include <rawio/photo_files.h>
#include <icc_profile.h>
#include "photo_builder.h"

using model::ErrorCode;
using model::ExistingFile;

namespace
{
class JpegFiles : public testing::Test
{
protected:
    TemporaryFolder folder;
    rawio::JpegFiles jpegs{toDisk()};
    model::Image image = testImage(100, 60);
};
}

TEST_F(JpegFiles, TheFileHoldsTheEncodedImage)
{
    const fs::path file = folder.path / fs::path(u8"\u6771\u4EAC.jpg");
    const auto written = jpegs.writeJpeg(image, file, {});
    ASSERT_TRUE(written) << written.error().message;
    const auto encoded = jpegs.encodeJpeg(image, {});
    ASSERT_TRUE(encoded);
    const Bytes data = readBytes(file);
    ASSERT_EQ(data.size(), encoded->size());
    EXPECT_EQ(std::memcmp(data.data(), encoded->data(), data.size()), 0);
    EXPECT_EQ(data[0], 0xFF);
    EXPECT_EQ(data[1], 0xD8);
    EXPECT_EQ(fileCount(folder.path), 1u);
}

TEST_F(JpegFiles, WrongArgumentsAreRejected)
{
    EXPECT_EQ(jpegs.encodeJpeg(image, {0}).error().code, ErrorCode::InvalidValue);
    EXPECT_EQ(jpegs.encodeJpeg(image, {101}).error().code, ErrorCode::InvalidValue);
    EXPECT_EQ(jpegs.encodeJpeg({}, {}).error().code, ErrorCode::InvalidValue);
    EXPECT_EQ(jpegs.encodeJpeg(testImage(70000, 1), {}).error().code, ErrorCode::InvalidValue);
    model::Image wrong = image;
    wrong.pixels.pop_back();
    EXPECT_EQ(jpegs.encodeJpeg(wrong, {}).error().code, ErrorCode::InvalidValue);
    wrong = image;
    wrong.format = model::OutputFormat::Rgb16;
    EXPECT_EQ(jpegs.writeJpeg(wrong, folder.path / "a.jpg", {}).error().code, ErrorCode::InvalidValue);
    EXPECT_EQ(fileCount(folder.path), 0u);
}

TEST_F(JpegFiles, AnExistingFileIsKept)
{
    const fs::path file = folder.write("a.jpg", std::string("the user's own file"));
    EXPECT_EQ(jpegs.writeJpeg(image, file, {}).error().code, ErrorCode::AlreadyExists);
    EXPECT_EQ(readBytes(file).size(), 19u);
    EXPECT_EQ(fileCount(folder.path), 1u);

    const auto replaced = jpegs.writeJpeg(image, file, {}, ExistingFile::Replace);
    ASSERT_TRUE(replaced) << replaced.error().message;
    EXPECT_EQ(readBytes(file).size(), jpegs.encodeJpeg(image, {})->size());
    EXPECT_EQ(fileCount(folder.path), 1u);
}

TEST_F(JpegFiles, AFailureLeavesNothingBehind)
{
    EXPECT_EQ(jpegs.writeJpeg(image, folder.path / "missing" / "a.jpg", {}).error().code, ErrorCode::NotFound);
    fs::create_directories(folder.path / "folder.jpg" / "inside");
    EXPECT_FALSE(jpegs.writeJpeg(image, folder.path / "folder.jpg", {}, ExistingFile::Replace));
    EXPECT_TRUE(fs::is_directory(folder.path / "folder.jpg" / "inside"));
    EXPECT_EQ(fileCount(folder.path), 1u);
}

TEST(IccProfile, HoldsTheColoursAndTheCurveOfItsSpace)
{
    for (const auto & [space, name] : color::OUTPUT_SPACE_NAMES)
    {
        const std::vector<uint8_t> data = rawio::iccProfile(space);
        const auto profile = rawio::parseRgbProfile(data);
        ASSERT_TRUE(profile) << name;
        EXPECT_LT((profile->to_xyz.cast<double>() - color::toXyzD50(space)).cwiseAbs().maxCoeff(), 4e-5) << name;
        const Eigen::Vector3f white = profile->to_xyz.rowwise().sum();
        EXPECT_LT((white - Eigen::Vector3f(0.9642f, 1.0f, 0.8249f)).cwiseAbs().maxCoeff(), 2e-5f) << name;
        const double power = color::powerOf(space);
        const double middle = 128.0 / 255.0;
        EXPECT_NEAR(profile->to_linear[1][128], power == 0.0 ? std::pow((middle + 0.055) / 1.055, 2.4) : std::pow(middle, power), 1e-4) << name;
        EXPECT_EQ(rawio::isSrgb(*profile), space == color::OutputSpace::Srgb) << name;
    }
}

TEST_F(JpegFiles, ProfileAndMetadataAreAddedOnlyWhenAsked)
{
    const auto text = [](const std::vector<std::byte> & jpeg) {
        return std::string(reinterpret_cast<const char *>(jpeg.data()), jpeg.size());
    };
    model::JpegOptions options;
    const std::string plain = text(*jpegs.encodeJpeg(image, options));
    EXPECT_EQ(plain.find("Exif"), std::string::npos);
    EXPECT_EQ(plain.find("ICC_PROFILE"), std::string::npos);

    using namespace std::chrono;
    options.colours = color::OutputSpace::Srgb;
    options.metadata.emplace();
    options.metadata->make = "Canon";
    options.metadata->model = "Canon EOS 77D";
    options.metadata->lens = std::string(1'000, 'L');
    options.metadata->capture_time = {local_days(2024y / February / 29) + 23h + 58min + 7s, -210min};
    options.metadata->iso = 102400;
    options.metadata->shutter_seconds = 1.0f / 250.0f;
    options.metadata->aperture = 5.6;
    const auto encoded = jpegs.encodeJpeg(image, options);
    ASSERT_TRUE(encoded) << encoded.error().message;
    const std::string jpeg = text(*encoded);

    const size_t jfif_end = 20, exif_header = 10;
    ASSERT_EQ(jpeg.substr(jfif_end, 2), "\xFF\xE1");
    const size_t exif_end = jfif_end + 2 + (uint8_t(jpeg[jfif_end + 2]) << 8 | uint8_t(jpeg[jfif_end + 3]));
    const std::string exif = jpeg.substr(jfif_end + exif_header, exif_end - jfif_end - exif_header);
    ASSERT_EQ(exif.substr(0, 4), std::string("II\x2a\0", 4));
    const auto has = [&](std::initializer_list<uint32_t> values) {
        std::string bytes;
        for (uint32_t value : values)
            for (int i = 0; i < 4; ++i)
                bytes += char(value >> (8 * i));
        return exif.find(bytes) != std::string::npos;
    };
    EXPECT_NE(exif.find("Canon EOS 77D"), std::string::npos);
    EXPECT_NE(exif.find("Phausis"), std::string::npos);
    EXPECT_NE(exif.find("2024:02:29 23:58:07"), std::string::npos);
    EXPECT_NE(exif.find("-03:30"), std::string::npos);
    EXPECT_LT(exif.size(), 1'000u);
    EXPECT_TRUE(has({1, 250}));
    EXPECT_TRUE(has({28, 5}));
    EXPECT_TRUE(has({0x00048832, 1, 102400}));
    EXPECT_TRUE(has({0x00030112, 1, 1}));

    const size_t profile_end = exif_end + 2 + (uint8_t(jpeg[exif_end + 2]) << 8 | uint8_t(jpeg[exif_end + 3]));
    EXPECT_EQ(jpeg.substr(exif_end + 4, 11), "ICC_PROFILE");
    EXPECT_EQ(jpeg.substr(0, jfif_end) + jpeg.substr(profile_end), plain);
}

TEST_F(JpegFiles, CameraAndTimeAreReadBack)
{
    using namespace std::chrono;
    rawio::PhotoFiles photos{fromDisk()};
    model::JpegOptions options;
    options.metadata.emplace();
    options.metadata->make = "Canon";
    options.metadata->model = "Canon EOS 77D";
    options.metadata->capture_time = {local_days(2024y / February / 29) + 23h + 58min + 7s, -210min};
    ASSERT_TRUE(jpegs.writeJpeg(image, folder.path / "a.jpg", options));
    const auto info = photos.readJpegInfo(folder.path / "a.jpg");
    ASSERT_TRUE(info) << info.error().message;
    EXPECT_EQ(info->metadata, *options.metadata);
    EXPECT_EQ(info->software, "Phausis");

    ASSERT_TRUE(jpegs.writeJpeg(image, folder.path / "plain.jpg", {}));
    EXPECT_EQ(photos.readJpegInfo(folder.path / "plain.jpg")->metadata, model::Metadata());

    const std::string big_endian("\xFF\xD8\xFF\xE1\x00\x22" "Exif\0\0MM\0\x2A\0\0\0\x08\0\x01\x01\x10\0\x02\0\0\0\x03R5\0\0\0\0\0\0\xFF\xD9", 40);
    EXPECT_EQ(photos.readJpegInfo(folder.write("b.jpg", big_endian))->metadata.model, "R5");
}

TEST_F(JpegFiles, TheThumbnailComesFromTheExifData)
{
    rawio::PhotoFiles photos{fromDisk()};
    const Bytes small = testJpeg(16, 12), large = testJpeg(400, 300);
    std::string tiff("II\x2A\0\x08\0\0\0" "\x01\0\x12\x01\x03\0\x01\0\0\0\x08\0\0\0" "\x1A\0\0\0"
        "\x02\0\x01\x02\x04\0\x01\0\0\0\x38\0\0\0" "\x02\x02\x04\0\x01\0\0\0" "????" "\0\0\0\0", 56);
    for (int i = 0; i < 4; ++i)
        tiff[size_t(48 + i)] = char(small.size() >> (8 * i));
    tiff.append(small.begin(), small.end());
    const size_t length = tiff.size() + 8;
    std::string file = std::string("\xFF\xD8\xFF\xE1") + char(length >> 8) + char(length) + std::string("Exif\0\0", 6) + tiff;
    file.append(large.begin() + 2, large.end());

    const auto thumbnail = photos.readThumbnail(folder.write("a.jpg", file), false);
    ASSERT_TRUE(thumbnail) << thumbnail.error().message;
    EXPECT_EQ(thumbnail->image.size, (model::Size{16, 12}));
    EXPECT_EQ(thumbnail->orientation, color::Orientation::Rotate270);
    EXPECT_EQ(photos.readThumbnail(folder.write("b.jpg", std::span(large)), false)->image.size, (model::Size{200, 150}))
        << "without one the photo itself";
    EXPECT_EQ(photos.readThumbnail(folder.write("c.jpg", file.substr(0, 100)), false).error().code, ErrorCode::Corrupt);
    EXPECT_EQ(photos.decodeThumbnail(std::as_bytes(std::span(small)))->image.size, (model::Size{16, 12}));
}

TEST_F(JpegFiles, DamagedExifIsAnError)
{
    rawio::PhotoFiles photos{fromDisk()};
    model::JpegOptions options;
    options.metadata.emplace();
    options.metadata->model = "Canon EOS 77D";
    const auto encoded = jpegs.encodeJpeg(image, options);
    const Bytes good(reinterpret_cast<const uint8_t *>(encoded->data()), reinterpret_cast<const uint8_t *>(encoded->data()) + 200);
    for (size_t size = 0; size < 100; ++size)
        EXPECT_EQ(photos.readJpegInfo(folder.write("a.jpg", std::span(good).first(size))).error().code, ErrorCode::Corrupt) << size;
    for (size_t at = 20; at < good.size(); ++at)
    {
        Bytes damaged = good;
        damaged[at] = 0xFF;
        const auto info = photos.readJpegInfo(folder.write("a.jpg", damaged));
        EXPECT_TRUE(info || info.error().code == ErrorCode::Corrupt) << at;
    }
}
