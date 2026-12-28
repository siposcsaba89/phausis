#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <format>
#include <fstream>
#include <mutex>
#include <set>
#include <thread>
#include <gtest/gtest.h>
#include <catalog/catalogue_file.h>
#include <core/file_system.h>
#include <logic/folder_tree.h>
#include <logic/gallery.h>
#include <logic/photo_listing.h>
#include "workspace_support.h"

using namespace desktop;

namespace
{
/// Stops at one folder until it may go on.
class WaitingDisk : public core::DiskFileSystem
{
public:
    model::Result<std::vector<fs::path>> fileNames(const fs::path & folder, const fs::path & start) override
    {
        std::unique_lock lock(m_mutex);
        if (!folder.empty() && folder == m_closed)
        {
            m_is_waiting = true;
            m_changed.notify_all();
            m_changed.wait(lock, [&] { return m_closed != folder; });
        }
        lock.unlock();
        return DiskFileSystem::fileNames(folder, start);
    }
    void close(const fs::path & folder)
    {
        const std::lock_guard lock(m_mutex);
        m_closed = folder;
        m_is_waiting = false;
        m_changed.notify_all();
    }
    bool waitUntilReached()
    {
        std::unique_lock lock(m_mutex);
        return m_changed.wait_for(lock, 10s, [this] { return m_is_waiting; });
    }
    void open()
    {
        const std::lock_guard lock(m_mutex);
        m_closed.clear();
        m_changed.notify_all();
    }
private:
    std::mutex m_mutex;
    std::condition_variable m_changed;
    fs::path m_closed;
    bool m_is_waiting = false;
};

class FolderReading : public WorkspaceTest
{
protected:
    FolderReading()
    {
        const fs::path base = fs::canonical(fs::temp_directory_path()) / std::format("pixellight_reading_{}",
            std::chrono::steady_clock::now().time_since_epoch().count());
        root = base / "photos";
        fs::create_directories(root);
        catalogue = catalog::openCatalogue(base / "catalogue.db");
        core::Services own = services();
        own.disk = disk;
        own.files = std::make_shared<core::EditFiles>(disk, base / "edits");
        own.catalogue = catalogue;
        workspace = std::make_unique<core::Workspace>(std::move(own), core::WorkspaceSettings());
        gallery.emplace(*workspace, ThumbnailServices{.source = source, .writer = writer}, Gallery::Callbacks{
            .on_change = [] {}, .on_problem = [](Message) {}, .on_ready = [] {},
            .watch = [this](const fs::path &, WatchOptions, std::function<void(FolderChanges)> on_change) {
                const std::lock_guard lock(mutex);
                changed = std::move(on_change);
                return std::make_shared<int>();
            },
            .folders = [this](const fs::path & folder) -> model::Result<std::vector<fs::path>> {
                std::vector<fs::path> names;
                for (const core::Subfolder & subfolder : disk->subfolders(folder).value_or(std::vector<core::Subfolder>()))
                    if (!subfolder.is_hidden)
                        names.push_back(subfolder.name);
                return names;
            }});
    }
    ~FolderReading() override
    {
        disk->open();
        gallery.reset();
        workspace.reset();
        catalogue.reset();
        std::error_code ignored;
        fs::remove_all(root.parent_path(), ignored);
    }

    fs::path add(const fs::path & file)
    {
        const fs::path path = root / file;
        fs::create_directories(path.parent_path());
        std::ofstream(path) << "pixels of " << core::toUtf8(file);
        return path;
    }
    bool hide(const fs::path & folder)
    {
        fs::create_directories(root / folder);
#ifdef _WIN32
        return std::system(std::format("attrib +h \"{}\"", (root / folder).string()).c_str()) == 0;
#else
        return true;
#endif
    }
    bool waitFor(const std::function<bool()> & reached)
    {
        for (int i = 0; i < 2000; ++i)
        {
            workspace->runPending();
            if (reached())
                return true;
            std::this_thread::sleep_for(5ms);
        }
        return false;
    }
    bool finish()
    {
        return waitFor([&] { return !gallery->isListing(); });
    }
    void change(FolderChanges changes)
    {
        const std::lock_guard lock(mutex);
        changed(std::move(changes));
    }
    std::set<std::string> names() const
    {
        std::set<std::string> result;
        for (const GalleryPhoto & photo : gallery->photos())
            if (!photo.is_gone)
                result.insert(photo.name);
        return result;
    }
    std::vector<std::string> tiles() const
    {
        std::vector<std::string> result;
        for (const FolderTile & tile : gallery->tiles())
            result.push_back(tile.name);
        return result;
    }
    PhotoListing list(const fs::path & folder)
    {
        PhotoListing listing{.root = folder};
        core::EditFiles edits(disk, root.parent_path() / "edits");
        EXPECT_TRUE(listPhotos(*disk, edits, catalogue.get(), {folder, true}, listing, [] { return true; }, [] {}).is_complete);
        return listing;
    }

    using Names = std::set<std::string>;
    fs::path root;
    std::shared_ptr<WaitingDisk> disk = std::make_shared<WaitingDisk>();
    std::shared_ptr<core::PhotoCatalogue> catalogue;
    std::mutex mutex;
    std::function<void(FolderChanges)> changed;
    std::optional<Gallery> gallery;
};

#ifdef _WIN32
const fs::path HIDDEN = "secret";
#else
const fs::path HIDDEN = ".secret";
#endif
}

TEST(Drives, AreTheRootsOfDisksAndSharedFolders)
{
#ifdef _WIN32
    EXPECT_TRUE(isDrive("E:\\"));
    EXPECT_FALSE(isDrive("E:\\photos"));
    EXPECT_TRUE(isDrive("\\\\server\\photos"));
    EXPECT_FALSE(isDrive("\\\\server\\photos\\2026"));
    EXPECT_EQ(driveOf("\\\\server\\photos\\2026\\05"), fs::path("\\\\server\\photos"));
#else
    EXPECT_TRUE(isDrive("/"));
    EXPECT_FALSE(isDrive("/photos"));
#endif
}

TEST_F(FolderReading, LeavesOutHiddenFoldersButKeepsWhatIsKnownAboutThem)
{
    add("a.CR2");
    add("trip/b.CR2");
    add(HIDDEN / "c.CR2");
    add(HIDDEN / "inside/d.CR2");
    ASSERT_TRUE(hide(HIDDEN));
    EXPECT_EQ(list(root / HIDDEN).photos.size(), 2u) << "it was opened itself";
    const PhotoListing listing = list(root);
    EXPECT_EQ(listing.photos.size(), 2u);
    EXPECT_EQ(listing.folders, (std::vector{root, root / "trip"}));
    EXPECT_EQ(catalogue->find(root / HIDDEN).size(), 2u);
    fs::remove_all(root / HIDDEN);
    list(root);
    EXPECT_TRUE(catalogue->find(root / HIDDEN).empty());
}

TEST_F(FolderReading, ChangesAreOnlyTakenFromFoldersThatWereRead)
{
    fs::create_directories(root / "read" / "new");
    fs::create_directories(root / "read" / "known");
    ASSERT_TRUE(hide(fs::path("read") / HIDDEN));
    const fs::path read = root / "read", known = read / "known";
    const FolderNames names{root.native(), read.native(), known.native()};
    const std::vector<ListedPlace> places{{read / "new", true}, {read / HIDDEN, true}, {known, false}, {root / "other", false}};
    EXPECT_EQ(placesToRead(*disk, places, names, true), (std::vector<ListedPlace>{{read / "new", true}, {known, false}}));
    EXPECT_EQ(placesToRead(*disk, places, names, false), (std::vector<ListedPlace>{{known, false}}));
    EXPECT_EQ(placesToRead(*disk, {{read, true}}, names, false), (std::vector<ListedPlace>{{read, false}, {known, false}}));
}

TEST_F(FolderReading, AFolderForJpegsIsLeftOutWhenAllBelongToRawFiles)
{
    add("a.CR2");
    add("JPEG/a.JPG");
    add("export/a.JPG");
    const auto left = [&] { return withoutTidied(*disk, root, {"JPEG", "export"}); };
    EXPECT_EQ(left(), (std::vector<fs::path>{"export"}));
    add("JPEG/b.JPG");
    EXPECT_EQ(left(), (std::vector<fs::path>{"JPEG", "export"}));
    fs::remove(root / "JPEG" / "b.JPG");
    add("JPEG/more/c.CR2");
    EXPECT_EQ(left(), (std::vector<fs::path>{"JPEG", "export"}));
}

TEST_F(FolderReading, TilesAreNoPhotos)
{
    add("photo.CR2");
    add("b/1.CR2");
    add("a/2.CR2");
    ASSERT_TRUE(hide(HIDDEN));
    gallery->openFolder(root);
    ASSERT_TRUE(finish());
    EXPECT_EQ(names(), Names{"photo.CR2"});
    EXPECT_EQ(tiles(), (std::vector<std::string>{"a", "b"}));
    EXPECT_EQ(gallery->readFolders(), std::vector{root});

    gallery->selectAll();
    EXPECT_EQ(gallery->selectedCount(), 1u);
    gallery->visitTile(1);
    EXPECT_EQ(gallery->currentTile(), 1);
    EXPECT_EQ(gallery->current(), -1);
    EXPECT_EQ(gallery->selectedCount(), 0u);
    gallery->select(0);
    EXPECT_EQ(gallery->currentTile(), -1);

    core::PhotoFilter filter;
    filter.is_jpeg = true;
    gallery->filter(filter);
    EXPECT_TRUE(gallery->shown().empty());
    EXPECT_EQ(tiles().size(), 2u);
    gallery->filter({});
    gallery->search("photo");
    EXPECT_TRUE(tiles().empty());
    gallery->search("");
    EXPECT_EQ(tiles().size(), 2u);
}

TEST_F(FolderReading, TilesFollowTheDisk)
{
    add("a/1.CR2");
    add("c/1.CR2");
    gallery->openFolder(root);
    gallery->visitFolder(root / "c");
    ASSERT_TRUE(finish());
    EXPECT_EQ(gallery->currentTile(), 1);
    fs::create_directory(root / "b");
    change({.folders = {root / "b"}});
    ASSERT_TRUE(waitFor([&] { return tiles().size() == 3; }));
    EXPECT_EQ(gallery->currentTile(), 2) << "the cursor stays on its folder";
    fs::remove_all(root / "c");
    change({.folders = {root / "c"}});
    ASSERT_TRUE(waitFor([&] { return tiles().size() == 2; }));
    EXPECT_EQ(gallery->currentTile(), 1);
}

TEST_F(FolderReading, TilesGetPicturesOfKnownPhotosOnly)
{
    for (const char * name : {"1.CR2", "2.CR2", "3.CR2", "4.CR2", "5.CR2"})
        add(fs::path("seen") / name);
    add("new/1.CR2");
    list(root / "seen");
    gallery->openFolder(root);
    ASSERT_TRUE(finish());
    ASSERT_TRUE(waitFor([&] { return gallery->tiles().size() == 2 && !gallery->tiles()[1].pictures.empty(); }));
    EXPECT_TRUE(gallery->tiles()[0].pictures.empty());
    EXPECT_EQ(gallery->tiles()[1].pictures.size(), 4u);
}

TEST_F(FolderReading, InsideForOneFolderOnly)
{
    add("a.CR2");
    add("trip/b.CR2");
    gallery->openFolder(root);
    ASSERT_TRUE(finish());
    gallery->select(0);
    gallery->includeSubfolders(true, true);
    EXPECT_TRUE(gallery->isReadingInside());
    ASSERT_TRUE(finish());
    EXPECT_TRUE(gallery->isOnlyHere());
    EXPECT_EQ(names(), (Names{"a.CR2", "b.CR2"}));
    EXPECT_TRUE(tiles().empty());
    ASSERT_GE(gallery->current(), 0);
    EXPECT_EQ(gallery->photos()[size_t(gallery->current())].name, "a.CR2");
    gallery->openFolder(root / "trip");
    EXPECT_FALSE(gallery->isOnlyHere());
    EXPECT_FALSE(gallery->hasSubfolders());
}

TEST_F(FolderReading, AStopKeepsWhatWasFoundAndReadsNothingMore)
{
    add("a.CR2");
    add("1/b.CR2");
    add("2/c.CR2");
    add("3/d.CR2");
    disk->close(root / "1");
    gallery->openFolder(root, true);
    ASSERT_TRUE(disk->waitUntilReached());
    std::this_thread::sleep_for(200ms);
    disk->close(root / "2");
    ASSERT_TRUE(disk->waitUntilReached());
    ASSERT_TRUE(waitFor([&] { return names() == Names{"a.CR2", "b.CR2"}; })) << "found photos appear while it reads";
    gallery->stopReading();
    EXPECT_FALSE(gallery->isListing());
    EXPECT_TRUE(gallery->isStopped());
    disk->open();
    EXPECT_EQ(gallery->readFolders(), (std::vector{root, root / "1"}));

    add("3/e.CR2");
    add("x.CR2");
    change({.files = {root / "3" / "e.CR2", root / "x.CR2"}, .folders = {root / "3"}});
    EXPECT_TRUE(waitFor([&] { return names().contains("x.CR2"); }));
    EXPECT_EQ(names(), (Names{"a.CR2", "b.CR2", "x.CR2"}));

    gallery->readAgain();
    ASSERT_TRUE(finish());
    EXPECT_FALSE(gallery->isStopped());
    EXPECT_EQ(names(), (Names{"a.CR2", "b.CR2", "c.CR2", "d.CR2", "e.CR2", "x.CR2"}));
}
