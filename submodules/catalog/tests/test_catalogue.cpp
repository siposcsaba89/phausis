#include <chrono>
#include <filesystem>
#include <gtest/gtest.h>
#include <catalog/catalogue_file.h>

namespace fs = std::filesystem;
using namespace core;

namespace
{
const fs::path HOME = fs::path(u8"D:/k\u00E9pek").make_preferred();
const PhotoDetails DETAILS{std::chrono::local_seconds(std::chrono::seconds(1'598'000'000)), "Canon EOS 6D", "EF50", 800, 0.004, 1.8, 50.0};

ListedPhoto photo(const fs::path & path, int rating = 0, uint64_t size = 100)
{
    return {{path}, rating > 0, {rating}, false, size, 7};
}

class Catalogue : public testing::Test
{
protected:
    Catalogue() : folder(fs::temp_directory_path() / ("pixellight_catalogue_" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())))
    {
        open();
    }
    ~Catalogue() override
    {
        catalogue.reset();
        std::error_code ignored;
        fs::remove_all(folder, ignored);
    }
    void open()
    {
        catalogue.reset();
        catalogue = catalog::openCatalogue(folder / "catalogue.db");
    }
    std::vector<KnownPhotoFacts> list(const fs::path & place, std::vector<ListedPhoto> photos)
    {
        return catalogue->update(place, photos);
    }

    fs::path folder;
    std::shared_ptr<PhotoCatalogue> catalogue;
};
}

TEST_F(Catalogue, KeepsWhatWasFoundOutWhileTheFileIsTheSame)
{
    const ListedPhoto a = photo(HOME / fs::path(u8"\u0151sz.CR2"), 3);
    EXPECT_FALSE(list(HOME, {a, photo(HOME / "b.CR2")})[0].details);
    catalogue->storeDetails(fileOf(a), DETAILS);
    catalogue->storeSharpness(fileOf(a), 12.5f);
    catalogue->storeEdit(a.photo, true, true, {5, Flag::Picked});
    open();
    const auto found = catalogue->find({});
    ASSERT_EQ(found.size(), 2u);
    const CataloguedPhoto & same = found[1];
    EXPECT_EQ(same.photo.photo, a.photo);
    EXPECT_EQ(fileOf(same.photo), fileOf(a));
    EXPECT_TRUE(same.photo.is_edited);
    EXPECT_EQ(same.photo.mark, (Mark{5, Flag::Picked}));
    EXPECT_EQ(same.facts, (KnownPhotoFacts{DETAILS, true, 12.5f}));
    const auto facts = list(HOME, {photo(a.photo.path, 1, 101), photo(HOME / "b.CR2")});
    EXPECT_EQ(facts[0], KnownPhotoFacts());
    EXPECT_EQ(catalogue->find(HOME)[1].photo.mark.rating, 1);
}

TEST_F(Catalogue, FindsTheNewestPhotosOfAFolder)
{
    const auto add = [&](const fs::path & path, int day) {
        list(path.parent_path(), {photo(path)});
        PhotoDetails details = DETAILS;
        details.capture_time = std::chrono::local_days(std::chrono::days(day));
        catalogue->storeDetails(fileOf(photo(path)), details);
    };
    add(HOME / "a/1.CR2", 1);
    add(HOME / "a/b/3.CR2", 3);
    add(HOME / "a/c/2.CR2", 2);
    add(HOME / "a b/4.CR2", 4);
    add(HOME / "a0/5.CR2", 5);
    const auto names = [&](const fs::path & folder, size_t limit) {
        std::vector<fs::path> found;
        for (const CataloguedPhoto & photo : catalogue->findNewest(folder, limit))
            found.push_back(photo.photo.photo.path);
        return found;
    };
    EXPECT_EQ(names(HOME / "a", 2), (std::vector<fs::path>{HOME / "a/b/3.CR2", HOME / "a/c/2.CR2"}));
    EXPECT_EQ(names(HOME / "a", 9).size(), 3u) << "nothing of its neighbours";
    EXPECT_EQ(names(HOME.parent_path(), 9).size(), 5u);
    EXPECT_TRUE(names(HOME / "nothing", 9).empty());
}

TEST_F(Catalogue, FollowsMovedPhotosAndForgetsWhatIsGone)
{
    const fs::path a = HOME / "a", b = HOME / "b";
    list(a, {photo(a / "1.CR2", 2), photo(a / "2.CR2"), photo(a / "3.CR2")});
    list(b, {});
    for (const char * name : {"1.CR2", "2.CR2"})
        catalogue->storeDetails(fileOf(photo(a / name)), DETAILS);
    catalogue->move(a / "1.CR2", b / "new.CR2");
    catalogue->move(a / "3.CR2", {});
    ASSERT_EQ(catalogue->find(a).size(), 1u);
    ASSERT_EQ(catalogue->find(b).size(), 1u);
    EXPECT_EQ(catalogue->find(b)[0].photo.photo.path, b / "new.CR2");
    EXPECT_EQ(catalogue->find(b)[0].photo.mark.rating, 2);
    EXPECT_EQ(catalogue->find(b)[0].facts.details, DETAILS);

    list(a, {});
    EXPECT_EQ(list(b, {photo(b / "2.CR2"), photo(b / "new.CR2")})[0].details, DETAILS) << "moved by another program";
    catalogue->keepFolders(HOME, {b});
    EXPECT_EQ(catalogue->folders(), std::vector{b});
}
