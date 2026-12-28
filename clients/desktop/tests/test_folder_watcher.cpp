#include <algorithm>
#include <condition_variable>
#include <fstream>
#include <mutex>
#include <unistd.h>
#include <gtest/gtest.h>
#include "system/folders.h"

namespace fs = std::filesystem;
using namespace desktop;

namespace
{
class Watching : public testing::Test
{
protected:
    Watching() : folder(fs::canonical(fs::temp_directory_path()) / ("pixellight_watching_" + std::to_string(::getpid())))
    {
        fs::create_directories(folder / "trip" / "day");
    }
    ~Watching() override
    {
        std::error_code ignored;
        fs::remove_all(folder, ignored);
    }

    std::shared_ptr<void> watch(WatchOptions options)
    {
        return watcher.function()(folder, options, [this](const FolderChanges & changes) {
            const std::lock_guard lock(mutex);
            seen.files.insert(seen.files.end(), changes.files.begin(), changes.files.end());
            seen.folders.insert(seen.folders.end(), changes.folders.begin(), changes.folders.end());
            seen.lost_track |= changes.lost_track;
            changed.notify_all();
        });
    }
    static void write(const fs::path & file)
    {
        std::ofstream(file) << "x";
    }
    bool waitFor(const std::function<bool(const FolderChanges &)> & condition)
    {
        std::unique_lock lock(mutex);
        return changed.wait_for(lock, std::chrono::seconds(10), [&] { return condition(seen); });
    }
    bool waitForFile(const fs::path & file)
    {
        return waitFor([&](const FolderChanges & changes) { return std::ranges::contains(changes.files, file); });
    }

    fs::path folder;
    std::mutex mutex;
    std::condition_variable changed;
    FolderChanges seen;
    system::FolderWatcher watcher;
};
}

TEST_F(Watching, FollowsNewAndRenamedFolders)
{
    const auto watched = watch({.with_subfolders = true, .files = true});
    ASSERT_TRUE(watched);
    write(folder / "trip" / "day" / "a.CR2");
    EXPECT_TRUE(waitForFile(folder / "trip" / "day" / "a.CR2"));
    fs::rename(folder / "trip", folder / "holiday");
    EXPECT_TRUE(waitFor([&](const FolderChanges & changes) {
        return std::ranges::contains(changes.folders, folder / "trip") && std::ranges::contains(changes.folders, folder / "holiday");
    }));
    write(folder / "holiday" / "day" / "b.CR2");
    EXPECT_TRUE(waitForFile(folder / "holiday" / "day" / "b.CR2"));
    fs::create_directories(folder / "new" / "inside");
    EXPECT_TRUE(waitFor([&](const FolderChanges & changes) { return std::ranges::contains(changes.folders, folder / "new"); }));
    write(folder / "new" / "inside" / "c.CR2");
    EXPECT_TRUE(waitForFile(folder / "new" / "inside" / "c.CR2"));
    EXPECT_FALSE(seen.lost_track);
    fs::remove_all(folder);
    EXPECT_TRUE(waitFor([](const FolderChanges & changes) { return changes.lost_track; }));
}

TEST_F(Watching, TwoWatchesOfOneFolderHaveTheirOwnChanges)
{
    auto files = watch({.files = true});
    const auto folders = watch({});
    ASSERT_TRUE(files && folders);
    files.reset();
    write(folder / "a.CR2");
    fs::create_directory(folder / "new");
    EXPECT_TRUE(waitFor([&](const FolderChanges & changes) { return std::ranges::contains(changes.folders, folder / "new"); }));
    EXPECT_TRUE(seen.files.empty());
}
