#include <atomic>
#include <thread>
#include <rawio/photo_files.h>
#include "photo_builder.h"

namespace
{
const int THREADS = 8;

void onThreads(const std::function<void(int)> & work)
{
    std::vector<std::jthread> threads;
    for (int i = 0; i < THREADS; ++i)
        threads.emplace_back(work, i);
}
}

TEST(Threads, OneObjectReadsManyPhotosAtOnce)
{
    TemporaryFolder folder;
    const auto samples = testSamples(300, 700);
    const std::vector<model::PhotoId> files = {
        {folder.write("a.CR2", makeCr2(samples))},
        {folder.write("a.ARW", makeArw(samples, ArwKind::LosslessTiles))},
        {folder.write("a.ORF", makeOrf(samples))},
        {folder.write("a.dng", makeDng(samples))},
    };
    rawio::PhotoFiles photos{fromDisk()};
    std::atomic<int> good = 0;
    onThreads([&](int thread) {
        for (int i = 0; i < 40; ++i)
        {
            const model::PhotoId & file = files[(thread + i) % files.size()];
            const auto info = photos.readInfo(file);
            const auto data = photos.readSensorData(file);
            const auto preview = photos.readPreview(file, 0);
            good += info && data && preview && toShorts(*data) == samples;
        }
    });
    EXPECT_EQ(good, THREADS * 40);
}

TEST(Threads, ObjectsStartAndStopTheLibraryAtAnyTime)
{
    TemporaryFolder folder;
    const model::PhotoId file{folder.write("a.dng", makeDng(testSamples()))};
    std::atomic<int> good = 0;
    onThreads([&](int) {
        for (int i = 0; i < 40; ++i)
            good += rawio::PhotoFiles(fromDisk()).readInfo(file).has_value();
    });
    EXPECT_EQ(good, THREADS * 40);
}

TEST(Threads, OnlyOneOfManyWritersGetsTheName)
{
    TemporaryFolder folder;
    rawio::JpegFiles jpegs{toDisk()};
    const model::Image image = testImage(100, 60);
    std::atomic<int> written = 0, refused = 0;
    onThreads([&](int) {
        const auto result = jpegs.writeJpeg(image, folder.path / "a.jpg", {});
        written += result.has_value();
        refused += !result && result.error().code == model::ErrorCode::AlreadyExists;
    });
    EXPECT_EQ(written, 1);
    EXPECT_EQ(refused, THREADS - 1);
    EXPECT_EQ(fileCount(folder.path), 1u);
}
