#include <rawio/jpeg_files.h>
#include "photo_builder.h"

using model::ErrorCode;
using model::ExistingFile;

namespace
{
class JpegFiles : public testing::Test
{
protected:
    TemporaryFolder folder;
    rawio::JpegFiles jpegs;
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

TEST_F(JpegFiles, QualityChangesTheSize)
{
    EXPECT_LT(jpegs.encodeJpeg(image, {30})->size(), jpegs.encodeJpeg(image, {99})->size());
}

TEST_F(JpegFiles, TransparencyIsIgnored)
{
    EXPECT_EQ(jpegs.encodeJpeg(testImage(100, 60, model::OutputFormat::Rgba8), {}).value(), jpegs.encodeJpeg(image, {}).value());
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
