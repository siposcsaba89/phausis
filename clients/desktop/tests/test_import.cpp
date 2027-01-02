#include <core/import_folders.h>
#include <gtest/gtest.h>
#include <logic/copy_speed.h>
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

TEST(Import, TheSpeedCountsBytesAndNotFiles)
{
    const core::Time start{};
    core::Job job{.items = {{{"a.CR2"}}, {{"a.JPG"}}}};
    CopySpeed speed({30'000'000, 10'000'000});
    speed.look(job, start);
    EXPECT_FALSE(speed.secondsLeft());
    job.items[0].progress = 0.25f;
    speed.look(job, start + std::chrono::seconds(5));
    EXPECT_EQ(speed.done(), 15'000'000u) << "a quarter of the progress is half of the copying";
    EXPECT_DOUBLE_EQ(speed.speed().value(), 3e6);
    EXPECT_NEAR(speed.secondsLeft().value(), 25.0 / 3.0, 1e-9);
    job.items[0].result = core::JobResult{};
    speed.look(job, start + std::chrono::seconds(20));
    EXPECT_DOUBLE_EQ(speed.speed().value(), 1e6) << "only the last seconds count";
    EXPECT_EQ(describeSpeed(ENGLISH, speed).size(), 2u);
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

TEST(Import, SinglePhotosAreLeftOut)
{
    const auto file = [](const std::string & name, size_t photo, uint64_t size, bool is_known = false) {
        const bool is_raw = name.ends_with("CR2");
        return core::ListedImport{.file = {.path = "Canon/DCIM/" + name, .size = size}, .is_raw = is_raw,
            .is_remembered = is_known, .photo = photo, .day = FIRST};
    };
    core::ImportList list{{file("a.CR2", 0, 100), file("a.JPG", 0, 10), file("b.CR2", 2, 200), file("c.CR2", 3, 400, true)}, {}};
    const core::ImportDay day{.day = FIRST, .new_files = {.raws = {1, 100}, .jpegs = {1, 10}, .alone = {1, 200}}, .known = {1, 400}};
    list.counts.days = {day};
    ImportPhotos photos(list, core::PairChoice::Both, false);
    ASSERT_EQ(photos.at(FIRST).size(), 3u) << "a raw file and its JPEG are one";
    ImportChoice choice;
    EXPECT_FALSE(ImportPhotos::describe(ENGLISH, choice, FIRST, photos.at(FIRST)[2]).note.empty()) << "imported before";

    EXPECT_EQ(photos.wantedPhotos(choice), 2u) << "three files";
    EXPECT_NE(startText(ENGLISH, 3, 2).find("2 photos (3 files)"), std::string::npos);
    photos.toggle(choice, FIRST, 0);
    EXPECT_EQ(photos.wantedPhotos(choice), 1u);
    EXPECT_EQ(choice.wantedFiles(list.counts), (core::FileAmount{1, 200}));
    DialogRow row = describeDay(ENGLISH, day, choice, {});
    EXPECT_TRUE(row.is_on && row.is_partly);
    EXPECT_EQ(choice.selection(list.counts).left_out, std::set<size_t>{0});
    photos.toggle(choice, FIRST, 2);
    EXPECT_FALSE(describeDay(ENGLISH, day, choice, {}).is_on) << "nothing is left of the day";
    photos.toggleDay(choice, day);
    EXPECT_EQ(choice.wantedFiles(day), (core::FileAmount{3, 310}));
    photos.toggleDay(choice, day);
    EXPECT_EQ(choice.wantedFiles(day), core::FileAmount());

    photos.toggle(choice, FIRST, 0);
    EXPECT_EQ(choice.wantedFiles(day), (core::FileAmount{2, 110})) << "one photo of a day that was left out";
    const std::vector<std::pair<ImportChoice::Day, size_t>> all = {{FIRST, 0}, {FIRST, 2}, {FIRST, 3}};
    photos.want(choice, all, true);
    EXPECT_EQ(choice.wantedFiles(day), (core::FileAmount{3, 310})) << "the one that was wanted stays, the known one is left alone";
    photos.want(choice, all, false);
    EXPECT_EQ(choice.wantedFiles(day), core::FileAmount());
    photos.toggle(choice, FIRST, 2);
    photos.wantDay(choice, day, false);
    EXPECT_EQ(choice.wantedFiles(day), core::FileAmount()) << "also when only a part was wanted";
    photos.toggle(choice, FIRST, 0);
    choice.files = core::PairChoice::Raw;
    ImportPhotos(list, choice.files, false).count(choice);
    EXPECT_EQ(choice.wantedFiles(day), (core::FileAmount{1, 100}));
}

TEST(Import, TheGalleryOpensTheNewPhotos)
{
    const fs::path root = "D:/photos", year = root / "2020";
    core::Job job;
    EXPECT_FALSE(importedPhotos(job, root));
    job.items = {copied(year / "2020_08_01/a.CR2"), copied(year / "2020_08_01/JPEG/a.JPG")};
    EXPECT_EQ(importedPhotos(job, root)->folder, year / "2020_08_01");
    EXPECT_FALSE(importedPhotos(job, root)->has_several_days);
    job.items.push_back(copied(year / "2020_08_02/b.CR2"));
    EXPECT_EQ(importedPhotos(job, root)->folder, year);
    EXPECT_TRUE(importedPhotos(job, root)->has_several_days);
    EXPECT_TRUE(importedPhotos(job, root)->other_days.empty());
    EXPECT_EQ(importedPhotos(job, root)->photos, (std::vector<fs::path>{year / "2020_08_02/b.CR2", year / "2020_08_01/a.CR2"}));
    job.items.push_back(copied(root / "2021/2021_01_01/c.CR2"));
    const auto last = importedPhotos(job, root);
    EXPECT_EQ(last->folder, root / "2021/2021_01_01") << "not the whole collection";
    EXPECT_FALSE(last->has_several_days);
    EXPECT_EQ(last->photos, std::vector<fs::path>{root / "2021/2021_01_01/c.CR2"});
    const std::string others = alsoImported(last->other_days)(ENGLISH);
    EXPECT_NE(others.find("2020_08_01, 2020_08_02"), std::string::npos) << others;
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
