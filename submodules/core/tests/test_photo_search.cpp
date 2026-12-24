#include <gtest/gtest.h>
#include <core/photo_changes.h>
#include <core/photo_filter.h>
#include <core/photo_search.h>
#include "workspace_support.h"

using namespace core;

namespace
{
class PhotoSearching : public WorkspaceTest
{
protected:
    std::string find(PhotoSearch search)
    {
        std::string names;
        searchPhotos(*workspace, std::move(search), 1s, [&](const model::Result<PhotoSearchResult> & result) {
            for (const CataloguedPhoto & photo : result.value().photos)
                names += toUtf8(photo.photo.photo.path.stem());
        });
        settle();
        return names;
    }
};
}

TEST_F(PhotoSearching, SeesUnsavedMarksAndSortsWithoutScoresLast)
{
    const std::filesystem::path folder = A.path.parent_path();
    ASSERT_EQ(find({.folder = folder, .sort_by = SortBy::Name}), "abc");
    static_cast<void>(startMarking(*workspace, {B}, {.rating = 4, .flag = Flag::Picked}));
    settle();
    EXPECT_EQ(find({.folder = folder, .filter = {.min_rating = 3}}), "b");
    EXPECT_EQ(find({.folder = folder, .name = "C.cr", .sort_by = SortBy::Name}), "c");
    EXPECT_EQ(find({.folder = folder, .sort_by = SortBy::Rating, .descending = true}), "bca");
    EXPECT_EQ(find({}), "") << "without a catalogue no folder is known";
    std::vector<std::optional<float>> scores;
    ASSERT_TRUE(startMeasuring(*workspace, {A, B}, [&](const PhotoFile & file, std::optional<float> score) {
        EXPECT_GT(file.size, 0u);
        scores.push_back(score);
    }));
    settle();
    EXPECT_EQ(scores, (std::vector<std::optional<float>>(2, 20.0f)));
}

TEST(PhotoFilters, APhotoMustFitEverything)
{
    PhotoDetails details{.camera = "Canon EOS 6D", .lens = "EF50", .iso = 800};
    details.capture_time = std::chrono::local_days(std::chrono::year(2020) / 8 / 1) + std::chrono::hours(23);
    const core::ListedPhoto photo{.photo = {"D:/photos/a.CR2"}, .mark = {3, Flag::Picked}, .is_edited = true};
    const auto fits = [&](const PhotoFilter & filter) { return filter.matches(photo, &details); };
    EXPECT_TRUE(fits({}));
    EXPECT_TRUE(fits({.min_rating = 3, .max_rating = 3, .flags = {Flag::None, Flag::Picked}, .is_edited = true, .camera = "Canon EOS 6D",
        .lens = "EF50", .min_iso = 800, .max_iso = 800, .from = parseDay("2020-08-01"), .to = parseDay("2020-08-01")}));
    EXPECT_FALSE(fits({.min_rating = 4}));
    EXPECT_FALSE(fits({.flags = {Flag::Rejected}}));
    EXPECT_FALSE(fits({.is_edited = false}));
    EXPECT_TRUE(fits({.is_jpeg = false}));
    EXPECT_FALSE(fits({.is_jpeg = true}));
    EXPECT_FALSE(fits({.min_iso = 801}));
    EXPECT_FALSE(fits({.to = parseDay("2020-07-31")}));
    EXPECT_FALSE((PhotoFilter{.min_iso = 100}.matches(photo, nullptr)));
    EXPECT_TRUE((PhotoFilter{.min_rating = 1}.matches(photo, nullptr)));
    EXPECT_FALSE(parseDay("2020-02-30"));
}
