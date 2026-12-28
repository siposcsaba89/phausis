#include "dev/script.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#endif

namespace desktop::dev
{
namespace
{
using Clock = std::chrono::steady_clock;

constexpr double LONGEST = 600'000.0;

double since(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

class Steps
{
public:
    explicit Steps(Application & application) : m_application(application) {}

    void one(double wait = 5.0)
    {
        const auto start = Clock::now();
        m_application.step(std::chrono::duration<double, std::milli>(wait));
        m_times.push_back(since(start));
    }
    template <typename Reached>
    double until(Reached reached)
    {
        const auto start = Clock::now();
        while (!reached() && since(start) < LONGEST)
            one();
        return since(start);
    }
    void report(const char * what)
    {
        std::ranges::sort(m_times);
        if (!m_times.empty())
            std::printf("  steps of the main thread while %s: %zu, half below %.1f ms, 99 %% below %.1f ms, longest %.1f ms\n", what,
                m_times.size(), m_times[m_times.size() / 2], m_times[m_times.size() * 99 / 100], m_times.back());
        m_times.clear();
    }
private:
    Application & m_application;
    std::vector<double> m_times;
};

uint64_t diskCalls()
{
#ifdef _WIN32
    IO_COUNTERS counters{};
    GetProcessIoCounters(GetCurrentProcess(), &counters);
    return counters.ReadOperationCount + counters.WriteOperationCount + counters.OtherOperationCount;
#else
    return 0;
#endif
}

void scroll(Application & application, Script & script, Steps & steps, const char * what)
{
    const model::Point middle = script.middleOf(script.find("#gallery"));
    for (int i = 0; i < 300; ++i)
    {
        script.wheel(i % 100 < 80 ? -3.0f : 3.0f, middle);
        steps.one(0.0);
        SDL_Delay(4);
    }
    steps.report(what);
    static_cast<void>(application);
}
}

int measureCatalogue(Application & application, Script & script, const std::filesystem::path & folder)
{
    Gallery & gallery = application.gallery();
    Steps steps(application);
    application.open(folder);
    steps.until([&] { return !gallery.isListing() && gallery.folder().has_value(); });
    const auto start = Clock::now();
    gallery.includeSubfolders(true, true);
    steps.until([&] { return !gallery.isListing() && gallery.folder().has_value() && gallery.count() > 0; });
    std::printf("%zu photos listed after %.0f ms, %zu of them have to be read\n", gallery.count(), since(start), gallery.unknownCount());
    steps.report("listing");
    if (gallery.unknownCount() > 0)
        scroll(application, script, steps, "scrolling and reading");
    steps.until([&] { return gallery.unknownCount() == 0; });
    std::printf("all are known after %.0f ms\n", since(start));
    steps.report("reading");
    script.settle();

    const auto measure = [&](const char * what, auto change) {
        const auto before = Clock::now();
        change();
        const double calculated = since(before);
        steps.one(0.0);
        std::printf("%-22s %6zu photos on %zu cards, %.1f ms, with the frame %.1f ms\n", what, gallery.shown().size(),
            gallery.entries().size(), calculated, since(before));
        script.settle();
    };
    std::string camera;
    for (const GalleryPhoto & photo : gallery.photos())
        if (photo.details && !photo.details->camera.empty())
            camera = photo.details->camera;
    measure("camera", [&] { gallery.filter({.camera = camera}); });
    measure("camera and ISO", [&] { gallery.filter({.camera = camera, .min_iso = 800}); });
    measure("3 stars", [&] { gallery.filter({.min_rating = 3}); });
    measure("no filter", [&] { gallery.filter({}); });
    measure("name \"1\"", [&] { gallery.search("1"); });
    measure("no name", [&] { gallery.search({}); });
    measure("by stars", [&] { gallery.sort({SortBy::Rating, true}); });
    measure("by name", [&] { gallery.sort({SortBy::Name, false}); });
    measure("by time", [&] { gallery.sort({SortBy::Time, true}); });
    steps.report("nothing");
    scroll(application, script, steps, "scrolling");

    const auto all = Clock::now();
    gallery.showAll(true);
    steps.until([&] { return !gallery.isListing(); });
    std::printf("all photos: %zu after %.0f ms\n", gallery.count(), since(all));
    steps.until([&] { return gallery.isIdle(); });
    std::printf("their folders are listed again after %.0f ms\n", since(all));
    steps.report("listing all again");
    return 0;
}

int measureFolder(Application & application, Script & script, const std::filesystem::path & folder)
{
    Gallery & gallery = application.gallery();
    Steps steps(application);
    const auto start = Clock::now();
    application.open(folder);
    const double first = steps.until([&] { return !gallery.tiles().empty() || (gallery.folder() && !gallery.isListing()); });
    steps.one(0.0);
    const double shown = since(start);
    steps.until([&] { return !gallery.isListing(); });
    std::printf("%zu tiles after %.0f ms, with their frame %.0f ms; %zu photos after %.0f ms; %zu folder read\n", gallery.tiles().size(),
        first, shown, gallery.count(), since(start), gallery.readFolderCount());
    steps.report("opening");
    script.settle();
    steps.until([&] { return gallery.isIdle(); });

    for (const double wait : {300.0, 1000.0, 5000.0})
    {
        script.click(script.middleOf(script.find("#show-inside")));
        const auto reading = Clock::now();
        steps.until([&] { return since(reading) > wait || (gallery.hasSubfolders() && !gallery.isListing()); });
        if (!gallery.isReadingInside())
        {
            std::printf("everything was read after %.0f ms: %zu folders, %zu photos\n", since(reading), gallery.readFolderCount(), gallery.count());
            return 0;
        }
        const auto stop = Clock::now();
        script.click(script.middleOf(script.find("#reading button")));
        steps.until([&] { return !gallery.isListing(); });
        const double stopped = since(stop);
        const size_t found = gallery.count();
        steps.until([&] { return since(stop) > 500.0; });
        const uint64_t before = diskCalls();
        steps.until([&] { return since(stop) > 2500.0; });
        std::printf("stopped after %.1f ms: %zu folders, %zu photos, later %zu photos; %llu calls of the disk from 0.5 to 2.5 s after it\n",
            stopped, gallery.readFolderCount(), found, gallery.count(), static_cast<unsigned long long>(diskCalls() - before));
        steps.report("reading inside");
        script.settle();
        script.click(script.middleOf(script.find("#show-inside")));
        steps.until([&] { return !gallery.hasSubfolders() && !gallery.isListing(); });
        script.settle();
    }
    return 0;
}
}
