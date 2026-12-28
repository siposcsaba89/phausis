#include <random>
#include <rawio/photo_files.h>
#include "photo_builder.h"

using model::ErrorCode;

namespace
{
#ifdef RAWDECODE_PANASONIC_DIFFERENCE_CODING
const int FORMATS = 14;
#else
const int FORMATS = 13;
#endif

const std::pair<const char *, Bytes> & photoFile(int format)
{
    static const std::pair<const char *, Bytes> files[] = {
        {"a.CR2", makeCr2(testSamples())},
        {"a.ARW", makeArw(testSamples(), ArwKind::Uncompressed)},
        {"b.ARW", makeArw(testSamples(), ArwKind::Compressed)},
        {"c.ARW", makeArw(testSamples(), ArwKind::LosslessTiles)},
        {"a.ORF", makeOrf(testSamples(300, 700))},
        {"a.dng", makeDng(testSamples())},
        {"a.NEF", makeNef(testSamples(), NefKind::Compressed)},
        {"b.NEF", makeNef(testSamples(), NefKind::Packed)},
        {"a.PEF", makePef(testSamples())},
        {"a.RAF", makeRaf(testSamples())},
        {"b.RAF", makeCompressedRaf(false, false)},
        {"c.RAF", makeCompressedRaf(true, false)},
        {"a.RW2", makeRw2(rw2Samples(false), 8)},
#ifdef RAWDECODE_PANASONIC_DIFFERENCE_CODING
        {"b.RW2", makeRw2(rw2Samples())},
#endif
    };
    return files[format];
}

class DamagedFiles : public testing::TestWithParam<int>
{
protected:
    void readEverything(const Bytes & data)
    {
        const model::PhotoId photo{folder.write(photoFile(GetParam()).first, data)};
        const auto info = photos.readInfo(photo);
        const auto samples = photos.readSensorData(photo);
        const auto preview = photos.readPreview(photo, 0);
        if (info && samples)
        {
            const size_t bytes = info->sensor.mosaic.data_format == color::SampleType::UInt16 ? 2 : 1;
            EXPECT_EQ(samples->size(), size_t(info->sensor.size.width) * info->sensor.size.height * bytes);
            EXPECT_FALSE(info->own_profiles.empty());
        }
        if (preview)
            EXPECT_EQ(preview->pixels.size(), size_t(preview->size.width) * preview->size.height * 3);
        for (const auto & error : {errorOf(info), errorOf(samples), errorOf(preview)})
            if (error)
            {
                EXPECT_FALSE(error->message.empty());
                EXPECT_TRUE(error->code == ErrorCode::Corrupt || error->code == ErrorCode::Unsupported ||
                    error->code == ErrorCode::NotFound || error->code == ErrorCode::IoFailure) << error->message;
            }
        opened += info.has_value();
    }

    template <typename T>
    static std::optional<model::Error> errorOf(const model::Result<T> & result)
    {
        return result ? std::nullopt : std::optional(result.error());
    }

    TemporaryFolder folder;
    rawio::PhotoFiles photos{fromDisk()};
    int opened = 0;
};
}

TEST_P(DamagedFiles, CutOffFilesGiveErrors)
{
    const Bytes & file = photoFile(GetParam()).second;
    for (size_t part = 0; part < 40; ++part)
        readEverything(Bytes(file.begin(), file.begin() + file.size() * part / 40));
    EXPECT_EQ(opened, 0);
}

TEST_P(DamagedFiles, ChangedBytesNeverCrash)
{
    const Bytes & file = photoFile(GetParam()).second;
    std::mt19937 random(20261223);
    for (int i = 0; i < 400; ++i)
    {
        Bytes damaged = file;
        for (int changes = 1 + int(random() % 6); changes > 0; --changes)
            damaged[random() % damaged.size()] = uint8_t(random() % 3 ? random() : 0xFF);
        readEverything(damaged);
    }
    EXPECT_GT(opened, 0);
}

INSTANTIATE_TEST_SUITE_P(Formats, DamagedFiles, testing::Range(0, FORMATS));

TEST(OtherFiles, GiveTheRightError)
{
    TemporaryFolder folder;
    rawio::PhotoFiles photos{fromDisk()};
    const auto code = [&](const fs::path & path) {
        const ErrorCode result = photos.readInfo({path}).error().code;
        EXPECT_EQ(photos.readSensorData({path}).error().code, result);
        EXPECT_EQ(photos.readPreview({path}, 0).error().code, result);
        return result;
    };
    EXPECT_EQ(code(folder.path / "missing.CR2"), ErrorCode::NotFound);
    EXPECT_EQ(code(folder.path / "missing" / "a.CR2"), ErrorCode::NotFound);
    EXPECT_EQ(code(folder.path), ErrorCode::Unsupported);
    EXPECT_EQ(code(folder.write("empty.CR2", Bytes{})), ErrorCode::Corrupt);
    EXPECT_EQ(code(folder.write("text.txt", std::string("This is only a text."))), ErrorCode::Unsupported);
    EXPECT_EQ(photos.readSensorData({folder.write("a.jpg", testJpeg(40, 30))}).error().code, ErrorCode::Unsupported);

    const std::string canon("\0\0\0\x18" "ftypcrx \0\0\0\1crx isom", 24);
    EXPECT_EQ(code(folder.write("a.CR3", canon)), ErrorCode::Corrupt);

    Bytes tiff = {'I', 'I', 42, 0, 0, 0, 0, 0};
    Directory root;
    root.longs(0x0100, {8}).longs(0x0101, {8}).text(0x010F, "NIKON CORPORATION");
    patch32(tiff, 4, root.appendTo(tiff));
    EXPECT_EQ(code(folder.write("a.NEF", tiff)), ErrorCode::Unsupported);
}
