#include <gtest/gtest.h>
#include <logic/read_ahead.h>
#include "workspace_support.h"

namespace
{
class CountingSource : public FakeSource
{
public:
    model::Result<std::vector<std::byte>> readSensorData(const model::PhotoId & photo) override
    {
        ++decoded[photo];
        if (while_decoding)
            std::exchange(while_decoding, nullptr)();
        return std::vector<std::byte>(4);
    }

    std::map<model::PhotoId, int> decoded;
    std::function<void()> while_decoding;
};

class ReadAheadTest : public testing::Test
{
protected:
    ReadAheadTest()
    {
        for (const model::PhotoId & photo : {A, B, C})
        {
            source->photos[photo] = photoInfo();
            files->files[photo.path] = "raw";
        }
    }
    void prepare(const model::PhotoId & photo)
    {
        photos.prepare(photo, workers);
        while (!workers.waiting.empty())
            workers.runOne();
    }
    /// How often the photo is decoded for the one who opens it.
    int open(const model::PhotoId & photo)
    {
        const int before = source->decoded[photo];
        EXPECT_TRUE(photos.readInfo(photo));
        EXPECT_EQ(photos.readSensorData(photo)->size(), 4u);
        return source->decoded[photo] - before;
    }

    std::shared_ptr<CountingSource> source = std::make_shared<CountingSource>();
    std::shared_ptr<FakeFiles> files = std::make_shared<FakeFiles>();
    ManualWorkers workers;
    desktop::ReadAhead photos{source, files, [](model::PhotoInfo & info, auto) { info.gain = 2.0f; }};
};
}

TEST_F(ReadAheadTest, GivesThePhotoAwayOnce)
{
    prepare(A);
    prepare(A);
    EXPECT_EQ(source->decoded[A], 1);
    EXPECT_EQ(photos.readInfo(A)->gain, 2.0f);
    EXPECT_EQ(open(A), 0);
    EXPECT_EQ(open(A), 1);
}

TEST_F(ReadAheadTest, AnotherPhotoDropsIt)
{
    prepare(A);
    EXPECT_EQ(open(B), 1);
    EXPECT_EQ(open(A), 1);
    prepare(A);
    photos.drop();
    EXPECT_EQ(open(A), 1);
}

TEST_F(ReadAheadTest, AChangedFileIsReadAgain)
{
    prepare(A);
    files->files[A.path] = "longer";
    EXPECT_EQ(open(A), 1);
    prepare(A);
    ++files->times[A.path];
    EXPECT_EQ(open(A), 1);
}

TEST_F(ReadAheadTest, NobodyWaitsForAPhotoThatIsBeingDecoded)
{
    source->while_decoding = [&] {
        EXPECT_EQ(open(A), 1);
        photos.prepare(B, workers);
        EXPECT_TRUE(workers.waiting.empty()) << "one at a time";
    };
    prepare(A);
    EXPECT_EQ(source->decoded[B], 1);
    EXPECT_EQ(open(B), 0);
}
