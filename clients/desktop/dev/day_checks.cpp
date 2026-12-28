#include <dev/script.h>

#include <algorithm>
#include <format>
#include <fstream>
#include <core/file_system.h>
#include <dev/report.h>

namespace desktop::dev
{
namespace
{
namespace fs = std::filesystem;

constexpr int MANY = 40;

/// Its content is no photo, so only the time of the file counts.
void makeFile(const fs::path & file, std::chrono::sys_days day, int minute)
{
    std::ofstream(file) << "test";
    fs::last_write_time(file, std::chrono::clock_cast<std::chrono::file_clock>(day + std::chrono::hours(12) + std::chrono::minutes(minute)));
}

std::string headings(Script & script)
{
    Rml::ElementList elements;
    script.find("#gallery")->QuerySelectorAll(elements, ".day-heading");
    std::ranges::sort(elements, {}, [](Rml::Element * element) { return element->GetAbsoluteOffset(Rml::BoxArea::Border).y; });
    std::string text;
    for (Rml::Element * element : elements)
        if (element->IsVisible(true))
            text += std::format("{}{}, {}, {}", text.empty() ? "" : " | ", element->QuerySelector(".date")->GetInnerRML(),
                element->QuerySelector(".count")->GetInnerRML(), element->QuerySelector(".text")->GetInnerRML());
    return text;
}
}

void checkDays(Application & application, Script & script, Report & report)
{
    using namespace std::chrono_literals;
    Gallery & gallery = application.gallery();
    const DayHeadings & shown = application.ui().gallery().headings();
    const fs::path root = *gallery.folder(), folder = root / "day check", event = folder / "Anna's wedding";
    const PhotoSort sorting = gallery.sorting();
    constexpr std::chrono::sys_days FRIDAY{2024y / 5 / 10}, SUNDAY{2024y / 5 / 12}, MONDAY{2024y / 5 / 13};
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    fs::create_directories(event);
    for (int i = 0; i < MANY; ++i)
        makeFile(folder / std::format("f{}.CR2", i), FRIDAY, i);
    for (int i = 0; i < 2; ++i)
        makeFile(event / std::format("s{}.CR2", i), SUNDAY, i);
    makeFile(event / "m0.CR2", MONDAY, 0);
    makeFile(folder / "m1.CR2", MONDAY, 1);
    SDL_SetWindowSize(application.window(), 1100, 700);
    SDL_SyncWindow(application.window());
    const float width = application.ui().gallery().cellWidth();
    application.ui().gallery().setCellWidth(GalleryView::SMALLEST_CELL);

    gallery.sort({SortBy::Time, true});
    gallery.openFolder(folder, true);
    bool is_too_early = false;
    script.waitUntil([&] {
        is_too_early |= !gallery.days().empty() && (gallery.isListing() || gallery.unknownCount() > 0);
        return !gallery.days().empty();
    });
    script.settle();
    const std::string all = headings(script);
    report.check("each day has a heading, as soon as all times are known", !is_too_early && all ==
        "Monday, 13 May 2024, 2 photos,  | Sunday, 12 May 2024, 2 photos, Anna's wedding | Friday, 10 May 2024, 40 photos, ", all);
    const auto click = [&](size_t day, SDL_Keymod modifiers = SDL_KMOD_NONE) {
        script.click(script.middleOf(shown.elementOf(gallery.days()[day])), modifiers);
        script.settle();
    };
    click(1);
    report.check("a click selects its photos", gallery.selection() == std::vector{gallery.shown()[2], gallery.shown()[3]} &&
        gallery.current() == gallery.shown()[2], std::format("{} selected", gallery.selectedCount()));
    click(2, SDL_KMOD_LCTRL);
    const bool added = gallery.selectedCount() == size_t(MANY) + 2;
    click(2);
    report.check("with Ctrl it adds them, also those out of sight", added && gallery.selectedCount() == size_t(MANY) &&
        std::ranges::all_of(gallery.selection(), [&](int photo) { return gallery.photos()[size_t(photo)].name.starts_with("f"); }),
        std::format("{} selected", gallery.selectedCount()));

    script.key(SDLK_END);
    script.settle();
    script.runFor(500);
    const bool is_scrolled = !shown.elementOf(gallery.days()[0]);
    gallery.select(gallery.shown()[6]);
    for (int i = 0; i < 2; ++i)
    {
        script.key(SDLK_LEFT);
        script.settle();
    }
    script.runFor(500);
    script.settle();
    Rml::Element * friday = shown.elementOf(gallery.days()[2]);
    report.check("the arrow keys show the heading above the first photos", is_scrolled && friday &&
        friday->GetAbsoluteOffset(Rml::BoxArea::Border).y >= script.find("#gallery")->GetAbsoluteOffset(Rml::BoxArea::Border).y);

    gallery.sort({SortBy::Name, false});
    script.settle();
    const std::string by_name = headings(script);
    gallery.sort({SortBy::Time, true});
    script.settle();
    script.key(SDLK_HOME);
    script.settle();
    script.runFor(500);
    script.settle();
    report.check("another order has none", by_name.empty() && headings(script) == all, by_name);

    bool stays = true;
    for (int i = 2; i < 6; ++i)
    {
        makeFile(event / std::format("s{}.CR2", i), SUNDAY, i);
        script.waitUntil([&] {
            stays &= gallery.days().size() == 3;
            return gallery.count() == size_t(MANY + 3 + i) && gallery.unknownCount() == 0;
        });
    }
    script.settle();
    report.check("photos that arrive are counted, and the headings stay", stays && headings(script).contains("Sunday, 12 May 2024, 6 photos"),
        headings(script));
    gallery.search("f3");
    script.settle();
    report.check("a search counts what it finds", headings(script) == "Friday, 10 May 2024, 11 photos, ", headings(script));
    gallery.search({});

    application.open(root);
    script.waitUntil([&] { return isSamePath(*gallery.folder(), root) && !gallery.isListing(); });
    gallery.sort(sorting);
    application.ui().gallery().setCellWidth(width);
    script.settle();
    fs::remove_all(folder, ignored);
}
}
