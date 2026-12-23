#include <core/import_folders.h>
#include <gtest/gtest.h>
#include <logic/import_messages.h>
#include "text_support.h"

using namespace desktop;
namespace fs = std::filesystem;

namespace
{
const std::chrono::year_month_day FIRST = std::chrono::year(2020) / 8 / 1, SECOND = std::chrono::year(2020) / 8 / 2;

core::JobItem item(const std::string & name, model::Result<core::JobResult> result)
{
    return {{fs::path("Canon/DCIM") / name}, std::move(result)};
}

core::JobItem copied(const fs::path & file)
{
    return item(file.filename().string(), core::JobResult{.file = file});
}
}

TEST(Import, CountsWhatIsChosen)
{
    core::ImportCounts counts;
    counts.days = {{.day = std::nullopt, .new_files = {.alone = {1, 1}}},
        {.day = FIRST, .new_files = {.raws = {2, 200}, .jpegs = {2, 20}, .alone = {1, 100}}, .videos = {1, 1000}},
        {.day = SECOND, .new_files = {.alone = {4, 400}}}};
    ImportChoice choice{.left_out = {SECOND}};
    EXPECT_EQ(choice.wantedFiles(counts), (core::FileAmount{6, 321}));
    choice.files = core::PairChoice::Raw;
    choice.videos = true;
    choice.leaves_out_unknown = true;
    EXPECT_EQ(choice.wantedFiles(counts), (core::FileAmount{4, 1300}));
    const core::ImportSelection selection = choice.selection(counts);
    EXPECT_EQ(selection.days, core::ImportDays{FIRST});
    EXPECT_FALSE(selection.without_day);
    EXPECT_TRUE(selection.videos);
}

TEST(Import, TheGalleryOpensTheNewPhotos)
{
    const fs::path root = "D:/photos", year = root / "2020";
    core::Job job;
    EXPECT_FALSE(importedPhotos(job, root, true));
    job.items = {copied(year / "2020_08_01/a.CR2"), copied(year / "2020_08_01/JPEG/a.JPG")};
    EXPECT_EQ(importedPhotos(job, root, true)->folder, year / "2020_08_01");
    job.items.push_back(copied(year / "2020_08_02/b.CR2"));
    EXPECT_EQ(importedPhotos(job, root, true)->folder, year);
    EXPECT_EQ(importedPhotos(job, root, true)->photos, (std::vector<fs::path>{year / "2020_08_02/b.CR2", year / "2020_08_01/a.CR2"}));
    EXPECT_EQ(importedPhotos(job, root, false)->folder, year / "2020_08_02");
    job.items.push_back(copied(root / "2021/2021_01_01/c.CR2"));
    EXPECT_EQ(importedPhotos(job, root, true)->folder, root / "2021/2021_01_01") << "not the whole collection";
}

TEST(Import, TheSummaryNamesFailedFiles)
{
    core::Job job;
    job.items = {copied("D:/photos/2020/a.CR2"), item("b.CR2", std::unexpected(model::Error{model::ErrorCode::Disconnected, ""}))};
    const DialogContent content = describeImport(ENGLISH, job);
    EXPECT_EQ(content.title, ENGLISH("import.incomplete"));
    ASSERT_TRUE(content.list && content.list->count == 1);
    EXPECT_EQ(content.list->row(0).label, "b.CR2");
    EXPECT_TRUE(isSourceGone(job));
}
