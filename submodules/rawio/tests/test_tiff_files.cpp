#include <cstring>
#include <map>
#include <rawio/jpeg_files.h>
#include <zlib.h>
#include "file_support.h"

using model::ErrorCode;
using model::ExistingFile;

namespace
{
model::Image gradient(int width, int height)
{
    model::Image image{{width, height}, model::OutputFormat::Rgb16, std::vector<std::byte>(size_t(width) * height * 6)};
    for (size_t i = 0; i < image.pixels.size() / 2; ++i)
    {
        const uint16_t value = uint16_t(i * 7919 + i / 3);
        std::memcpy(&image.pixels[i * 2], &value, 2);
    }
    return image;
}

class Tiff
{
public:
    explicit Tiff(Bytes data) : m_data(std::move(data)) { readDirectory(number(4, 4)); }

    std::vector<uint32_t> values(uint16_t tag) const
    {
        const auto [type, count, at] = m_entries.at(tag);
        const size_t size = type == 3 ? 2 : type == 4 ? 4 : 1;
        const size_t start = count * size <= 4 ? at : number(at, 4);
        std::vector<uint32_t> result;
        for (size_t i = 0; i < count; ++i)
            result.push_back(number(start + i * size, size));
        return result;
    }
    void readDirectory(size_t at)
    {
        for (size_t i = 0; i < number(at, 2); ++i)
            m_entries[uint16_t(number(at + 2 + i * 12, 2))] = {number(at + 4 + i * 12, 2), number(at + 6 + i * 12, 4),
                at + 10 + i * 12};
    }
    std::vector<std::byte> pixels() const
    {
        std::vector<uint16_t> all;
        const size_t width = values(256)[0];
        for (size_t i = 0; i < values(273).size(); ++i)
        {
            std::vector<uint16_t> strip(width * 3 * values(278)[0]);
            uLongf size = uLongf(strip.size() * 2);
            EXPECT_EQ(uncompress(reinterpret_cast<Bytef *>(strip.data()), &size, &m_data.at(values(273)[i]),
                values(279)[i]), Z_OK);
            strip.resize(size / 2);
            for (size_t k = 0; k < strip.size(); ++k)
                if (k % (width * 3) >= 3)
                    strip[k] = uint16_t(strip[k] + strip[k - 3]);
            all.insert(all.end(), strip.begin(), strip.end());
        }
        const auto bytes = std::as_bytes(std::span(all));
        return {bytes.begin(), bytes.end()};
    }
private:
    struct Entry
    {
        uint32_t type;
        uint32_t count;
        size_t at;
    };

    uint32_t number(size_t at, size_t size) const
    {
        uint32_t result = 0;
        for (size_t i = 0; i < size; ++i)
            result |= uint32_t(m_data.at(at + i)) << (8 * i);
        return result;
    }

    Bytes m_data;
    std::map<uint16_t, Entry> m_entries;
};

/// The disk is full after the header.
class FullDisk : public model::FileWriter
{
public:
    explicit FullDisk(std::unique_ptr<model::FileWriter> file) : m_file(std::move(file)) {}
    model::Result<void> append(std::span<const std::byte> data) override
    {
        return m_appended++ == 0 ? m_file->append(data) : std::unexpected(model::Error{ErrorCode::IoFailure, "the disk is full"});
    }
    model::Result<void> rewriteStart(std::span<const std::byte> data) override { return m_file->rewriteStart(data); }
    model::Result<void> finish() override { return m_file->finish(); }
private:
    std::unique_ptr<model::FileWriter> m_file;
    int m_appended = 0;
};

class TiffFiles : public testing::Test
{
protected:
    TemporaryFolder folder;
    rawio::JpegFiles writer{toDisk()};
};
}

TEST_F(TiffFiles, EveryBitComesBackFromAllStrips)
{
    for (const auto & [width, height] : {std::pair(1, 1), std::pair(501, 1300)})
    {
        const model::Image image = gradient(width, height);
        const fs::path file = folder.path / std::format("{}.tif", width);
        const auto written = writer.writeTiff(image, file, {});
        ASSERT_TRUE(written) << written.error().message;
        const Tiff tiff(readBytes(file));
        EXPECT_EQ(tiff.values(258), (std::vector<uint32_t>{16, 16, 16}));
        EXPECT_EQ(tiff.values(257)[0], uint32_t(height));
        EXPECT_EQ(tiff.pixels(), image.pixels);
    }
}

TEST_F(TiffFiles, ProfileAndMetadataAreInside)
{
    model::TiffOptions options{.colours = color::OutputSpace::Srgb, .metadata = model::Metadata()};
    options.metadata->model = "Canon EOS 77D";
    options.metadata->iso = 800;
    ASSERT_TRUE(writer.writeTiff(gradient(10, 10), folder.path / "a.tif", options));
    Tiff tiff(readBytes(folder.path / "a.tif"));
    const std::vector<uint32_t> model = tiff.values(272), profile = tiff.values(34675);
    EXPECT_EQ(std::string(model.begin(), model.end() - 1), "Canon EOS 77D");
    EXPECT_EQ(std::string(profile.begin() + 36, profile.begin() + 40), "acsp");
    tiff.readDirectory(tiff.values(34665)[0]);
    EXPECT_EQ(tiff.values(34855)[0], 800u);
}

TEST_F(TiffFiles, FailuresLeaveNothingBehindAndExistingFilesStay)
{
    const fs::path file = folder.write("a.tif", std::string("the user's own file"));
    const model::Image image = gradient(20, 10);
    EXPECT_EQ(writer.writeTiff(image, file, {}).error().code, ErrorCode::AlreadyExists);
    EXPECT_EQ(readBytes(file).size(), 19u);
    model::Image wrong = image;
    wrong.format = model::OutputFormat::Rgb8;
    EXPECT_EQ(writer.writeTiff(wrong, folder.path / "b.tif", {}).error().code, ErrorCode::InvalidValue);
    wrong = image;
    wrong.pixels.pop_back();
    EXPECT_EQ(writer.writeTiff(wrong, file, {}, ExistingFile::Replace).error().code, ErrorCode::InvalidValue);
    EXPECT_EQ(writer.writeTiff(image, folder.path / "missing" / "a.tif", {}).error().code, ErrorCode::NotFound);
    EXPECT_EQ(readBytes(file).size(), 19u);
    EXPECT_EQ(fileCount(folder.path), 1u);
    ASSERT_TRUE(writer.writeTiff(image, file, {}, ExistingFile::Replace));
    EXPECT_EQ(Tiff(readBytes(file)).pixels(), image.pixels);
    EXPECT_EQ(fileCount(folder.path), 1u);
}

TEST_F(TiffFiles, AFullDiskKeepsTheOldFile)
{
    const fs::path file = folder.write("a.tif", std::string("the older export"));
    rawio::JpegFiles full([save = toDisk()](const fs::path & path, ExistingFile existing) {
        return save(path, existing).transform([](std::unique_ptr<model::FileWriter> opened) -> std::unique_ptr<model::FileWriter> {
            return std::make_unique<FullDisk>(std::move(opened));
        });
    });
    const auto written = full.writeTiff(gradient(20, 10), file, {}, ExistingFile::Replace);
    ASSERT_FALSE(written);
    EXPECT_EQ(written.error().code, ErrorCode::IoFailure);
    EXPECT_EQ(written.error().message, "a.tif: the disk is full");
    EXPECT_EQ(readBytes(file).size(), 16u);
    EXPECT_EQ(fileCount(folder.path), 1u);
}
