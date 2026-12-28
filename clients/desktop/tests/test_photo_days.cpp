#include <gtest/gtest.h>
#include <logic/photo_days.h>
#include "text_support.h"

using namespace desktop;

namespace
{
using namespace std::chrono_literals;

constexpr std::chrono::local_days FRIDAY{std::chrono::year(2026) / 8 / 14};

ListedFile taken(const std::filesystem::path & file, std::optional<std::chrono::local_seconds> time, int64_t file_time = 0)
{
    ListedFile result({file, 1, file_time});
    result.capture_time = time;
    return result;
}

std::vector<PhotoDay> daysIn(const std::vector<ListedFile> & photos, const std::filesystem::path & folder)
{
    return daysOf(int(photos.size()), [&](int i) -> const ListedFile & { return photos[size_t(i)]; }, folder);
}
}

TEST(PhotoDays, ANewOneBeginsAtMidnight)
{
    const std::filesystem::path folder = std::filesystem::path("trip").make_preferred();
    const auto days = daysIn({taken(folder / "a.CR2", FRIDAY + 24h), taken(folder / "b.CR2", FRIDAY + 24h - 1s), taken(folder / "c.CR2", FRIDAY)}, folder);
    EXPECT_EQ(days, (std::vector<PhotoDay>{{FRIDAY + std::chrono::days(1), 0, 1, ""}, {FRIDAY, 1, 2, ""}}));
    EXPECT_TRUE(daysIn({}, folder).empty());
}

TEST(PhotoDays, NameTheFolderWhenThereIsOnlyOne)
{
    const std::filesystem::path root("year"), wedding = root / "wedding", walk = root / "walk";
    const auto days = daysIn({taken(wedding / "a.CR2", FRIDAY), taken(wedding / "b.CR2", FRIDAY), taken(wedding / "c.CR2", FRIDAY - 24h),
        taken(walk / "d.CR2", FRIDAY - 24h), taken(root / "e.CR2", FRIDAY - 48h), taken(walk / "f.CR2", FRIDAY - 72h)}, root);
    ASSERT_EQ(days.size(), 4u);
    EXPECT_EQ(days[0].folder, "wedding");
    EXPECT_EQ(days[1].folder, "");
    EXPECT_EQ(days[2].folder, "");
    EXPECT_EQ(days[3].folder, "walk");
}

TEST(PhotoDays, LeaveOutAFolderNameThatIsOnlyADate)
{
    const auto folderOf = [](const char * name) { return daysIn({taken(std::filesystem::path("year") / name / "a.CR2", FRIDAY)}, "year").at(0).folder; };
    for (const char * date : {"2026_08_14", "2026-08-14", "20260814", "2026. 08. 14."})
        EXPECT_EQ(folderOf(date), "");
    for (const char * name : {"2026_08_14 Buda", "2026", "12345678", "100CANON"})
        EXPECT_EQ(folderOf(name), name);
}

TEST(PhotoDays, APhotoWithoutACaptureTimeHasTheDayOfItsFile)
{
    const auto time = std::chrono::clock_cast<std::chrono::file_clock>(std::chrono::sys_days(std::chrono::year(2026) / 8 / 14) + 12h);
    const int64_t ticks = std::chrono::duration_cast<std::filesystem::file_time_type::duration>(time.time_since_epoch()).count();
    EXPECT_EQ(daysIn({taken("a.JPG", FRIDAY + 1h), taken("b.JPG", std::nullopt, ticks)}, {}).size(), 1u);
}

TEST(PhotoDays, HaveATitleInTheLanguageOfTheProgram)
{
    EXPECT_EQ(dayTitle(ENGLISH, FRIDAY), "Friday, 14 Aug 2026");
    EXPECT_EQ(dayTitle(textsIn("hu"), FRIDAY), reinterpret_cast<const char *>(u8"2026. aug. 14., p\u00E9ntek"));
}
