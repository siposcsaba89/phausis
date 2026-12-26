#include "dev/script.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <format>
#include <rawio/jpeg_files.h>
#include "dev/report.h"
#include "system/screen_colours.h"

namespace desktop::dev
{
namespace
{
using Pixel = std::array<int, 3>;

constexpr int PATCH = 96;
constexpr std::array<Pixel, 24> PATCHES{{{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 0}, {0, 255, 255}, {255, 0, 255},
    {200, 40, 30}, {60, 160, 50}, {30, 60, 170}, {242, 166, 90}, {240, 200, 180}, {224, 172, 140}, {190, 130, 100}, {120, 75, 55},
    {70, 130, 180}, {40, 70, 30}, {0, 0, 0}, {16, 16, 16}, {64, 64, 64}, {118, 118, 118}, {160, 160, 160}, {200, 200, 200},
    {240, 240, 240}, {255, 255, 255}}};
constexpr int COLUMNS = 8;

double now()
{
    return double(SDL_GetTicksNS()) * 1e-6;
}

Pixel converted(const Pixel & pixel, const ScreenMatrix & matrix)
{
    std::array<double, 3> linear{};
    for (size_t i = 0; i < 3; ++i)
    {
        const double value = pixel[i] / 255.0;
        linear[i] = value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
    }
    Pixel result{};
    for (size_t i = 0; i < 3; ++i)
    {
        const double sum = matrix[i * 3] * linear[0] + matrix[i * 3 + 1] * linear[1] + matrix[i * 3 + 2] * linear[2];
        const double value = std::clamp(sum, 0.0, 1.0);
        result[i] = int(std::lround(255.0 * (value <= 0.0031308 ? value * 12.92 : 1.055 * std::pow(value, 1.0 / 2.4) - 0.055)));
    }
    return result;
}

Pixel pixelAt(const model::Image & image, size_t index)
{
    const auto value = [&](size_t channel) { return int(image.pixels[index * 4 + channel]); };
    return {value(0), value(1), value(2)};
}

bool isGrey(const Pixel & pixel)
{
    return pixel[0] == pixel[1] && pixel[1] == pixel[2];
}

int difference(const Pixel & a, const Pixel & b)
{
    return std::max({std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2])});
}

std::string textOf(const Pixel & pixel)
{
    return std::format("{} {} {}", pixel[0], pixel[1], pixel[2]);
}

class Pictures
{
public:
    Pictures(Application & application, Script & script, Report & report, const std::filesystem::path & folder,
        const ScreenMatrix & matrix) :
        m_application(application), m_script(script), m_report(report), m_folder(folder), m_matrix(matrix)
    {
    }

    model::Image draw(bool converts)
    {
        m_application.graphics().screen().convertImages(converts);
        m_application.drawToImage(model::Size{1600, 900});
        m_script.settle();
        return m_application.graphics().screen().readImage();
    }
    /// What is transparent is mixed after the conversion, so there the numbers differ a little. The wanted share is of the
    /// colours within 2, in percent.
    void compare(const std::string & name, double wanted_share = 98.0)
    {
        const model::Image before = draw(false), after = draw(true), again = draw(false);
        size_t greys = 0, changed_greys = 0, colours = 0;
        std::vector<int> errors;
        for (size_t i = 0; i < before.pixels.size() / 4; ++i)
        {
            const Pixel old = pixelAt(before, i), now = pixelAt(after, i);
            if (isGrey(old))
            {
                ++greys;
                changed_greys += old != now;
                continue;
            }
            ++colours;
            errors.push_back(difference(converted(old, m_matrix), now));
        }
        std::ranges::sort(errors);
        const auto share = [&](int limit) {
            return errors.empty() ? 0.0 : 100.0 * double(std::ranges::upper_bound(errors, limit) - errors.begin()) / double(errors.size());
        };
        m_report.check(name, changed_greys <= (wanted_share < 98.0 ? greys / 1000 : 0) && share(2) > wanted_share && before.pixels == again.pixels,
            std::format("{} greys, {} changed; {} colours, {:.2f} % within 1 and {:.2f} % within 2 of the calculated number, 95 % {}, largest difference {}",
                greys, changed_greys, colours, share(1), share(2), errors.empty() ? 0 : errors[errors.size() * 95 / 100],
                errors.empty() ? 0 : errors.back()));
        save(before, name + "_srgb");
        save(after, name + "_converted");
    }
    void save(const model::Image & rgba, const std::string & name) const
    {
        model::Image rgb{rgba.size, model::OutputFormat::Rgb8, {}};
        for (size_t i = 0; i < rgba.pixels.size(); i += 4)
            rgb.pixels.insert(rgb.pixels.end(), {rgba.pixels[i], rgba.pixels[i + 1], rgba.pixels[i + 2]});
        std::string file = name + ".jpg";
        std::ranges::replace(file, ' ', '_');
        if (const auto written = rawio::JpegFiles().writeJpeg(rgb, m_folder / file, {.quality = 97}, model::ExistingFile::Replace); !written)
            std::fprintf(stderr, "%s\n", written.error().message.c_str());
    }
private:
    Application & m_application;
    Script & m_script;
    Report & m_report;
    std::filesystem::path m_folder;
    ScreenMatrix m_matrix;
};

void printScreen(SDL_Window * window)
{
    const double start = now();
    const ScreenColours screen = system::screenColours(window);
    const double time = now() - start;
    std::printf("This screen, read in %.1f ms: %s, %s, profile of %zu bytes%s\n", time, screen.id.empty() ? "without a name" : "with a name",
        screen.is_managed ? "Windows manages the colours" : "Windows does not manage the colours", screen.profile.size(),
        screen.profile_name.empty() ? "" : (" \"" + screen.profile_name + "\"").c_str());
    if (const auto & found = screen.primaries)
        std::printf("Red %.4f %.4f, green %.4f %.4f, blue %.4f %.4f, white %.4f %.4f\n", found->red.x, found->red.y, found->green.x,
            found->green.y, found->blue.x, found->blue.y, found->white.x, found->white.y);
    for (const ScreenChoice choice : {ScreenChoice::Automatic, ScreenChoice::Standard, ScreenChoice::Wide})
    {
        static constexpr const char * SOURCES[] = {"nothing to convert", "managed by Windows", "profile", "the screen's own data", "Display P3 assumed"};
        const ScreenConversion conversion = chooseConversion(screen, choice);
        std::printf("%s: %s", std::string(nameOf(choice)).c_str(), SOURCES[size_t(conversion.source)]);
        if (conversion.matrix)
            for (size_t i = 0; i < 9; ++i)
                std::printf("%s%.4f", i % 3 == 0 ? " | " : " ", (*conversion.matrix)[i]);
        std::printf("\n");
    }
}

void showPatches(Application & application, Script & script, const std::filesystem::path & folder)
{
    model::Image image{{COLUMNS * PATCH, int(PATCHES.size()) / COLUMNS * PATCH}, model::OutputFormat::Rgb8, {}};
    for (int y = 0; y < image.size.height; ++y)
        for (int x = 0; x < image.size.width; ++x)
            for (const int value : PATCHES[size_t(y / PATCH * COLUMNS + x / PATCH)])
                image.pixels.push_back(std::byte(value));
    const std::filesystem::path file = folder / "patches.jpg";
    if (const auto written = rawio::JpegFiles().writeJpeg(image, file, {.quality = 100}, model::ExistingFile::Replace); !written)
        std::fprintf(stderr, "%s\n", written.error().message.c_str());
    application.open(file);
    script.waitUntil([&] {
        const core::Document * document = application.editor().document();
        return !application.isInGallery() && document && document->photo().path == file;
    });
    script.key(SDLK_1, SDL_KMOD_LCTRL);
    script.settle();
}

void printPatches(Application & application, Script & script, Report & report, Pictures & pictures, const ScreenMatrix & matrix)
{
    const model::Image before = pictures.draw(false), after = pictures.draw(true);
    const model::Point middle = script.middleOf(script.find("#photo"));
    int largest = 0;
    bool greys_stay = true;
    for (size_t i = 0; i < PATCHES.size(); ++i)
    {
        const int column = int(i) % COLUMNS, row = int(i) / COLUMNS;
        const int x = int(middle.x) + (2 * column - COLUMNS + 1) * PATCH / 2;
        const int y = int(middle.y) + (2 * row - int(PATCHES.size()) / COLUMNS + 1) * PATCH / 2;
        const size_t index = size_t(y) * size_t(before.size.width) + size_t(x);
        const Pixel old = pixelAt(before, index), now = pixelAt(after, index), wanted = converted(old, matrix);
        largest = std::max(largest, difference(now, wanted));
        greys_stay &= !isGrey(old) || old == now;
        std::printf("  %-12s -> %-12s calculated %s\n", textOf(old).c_str(), textOf(now).c_str(), textOf(wanted).c_str());
    }
    report.check("patches of known colours", largest <= 1 && greys_stay && !application.isInGallery(), std::format("largest difference {}", largest));
}

/// The dialog, and what happens when the screen changes.
void checkChoice(Application & application, Script & script, Report & report, Pictures & pictures, ScreenColours & screen)
{
    Dialogs & dialogs = application.dialogs();
    const auto converts = [&] { return pictures.draw(true).pixels != pictures.draw(false).pixels; };
    const auto changeTo = [&](const ScreenColours & other, SDL_EventType type) {
        screen = other;
        SDL_Event event{};
        event.type = type;
        SDL_PushEvent(&event);
        script.settle();
    };
    const auto open = [&] {
        script.click(script.middleOf(script.find("#screen-button")));
        script.settle();
    };
    const auto choose = [&](int item) {
        open();
        script.click(script.middleOf(dialogs.document().QuerySelector(".setting .opener")));
        script.settle();
        script.click(script.middleOf(dialogs.document().QuerySelector(std::format("#menu > div:nth-child({}) button", item))));
        script.settle();
        const bool result = dialogs.isDialog();
        script.key(SDLK_ESCAPE);
        script.settle();
        return result && !dialogs.isOpen();
    };
    const ScreenColours first = screen;
    ScreenColours second = first, managed = first, standard = first;
    second.id = "another screen";
    managed.is_managed = true;
    standard.primaries = SRGB;
    const bool at_start = converts();
    const bool chosen = choose(2);
    report.check("Standard switches the conversion off at once", at_start && chosen && !converts());
    changeTo(second, SDL_EVENT_WINDOW_DISPLAY_CHANGED);
    const bool on_second = converts();
    changeTo(first, SDL_EVENT_WINDOW_DISPLAY_CHANGED);
    report.check("each screen has a choice of its own", on_second && !converts());
    const bool wide = choose(3) && converts();
    changeTo(managed, SDL_EVENT_WINDOW_HDR_STATE_CHANGED);
    const bool while_managed = converts();
    open();
    report.check("nothing is converted while Windows does it, also with Wide", wide && !while_managed &&
        !dialogs.document().QuerySelector(".setting .opener"));
    pictures.save(pictures.draw(false), "dialog managed");
    script.key(SDLK_ESCAPE);
    changeTo(first, SDL_EVENT_WINDOW_FOCUS_GAINED);
    const bool again = converts();
    changeTo(standard, SDL_EVENT_WINDOW_ICCPROF_CHANGED);
    open();
    pictures.save(pictures.draw(false), "dialog display p3 assumed");
    script.key(SDLK_ESCAPE);
    script.settle();
    const bool automatic = choose(1) && !converts();
    report.check("back to Windows doing nothing, and to a standard screen", again && automatic);
    open();
    pictures.save(pictures.draw(false), "dialog standard screen");
    script.key(SDLK_ESCAPE);
    changeTo(first, SDL_EVENT_WINDOW_ICCPROF_CHANGED);
    open();
    pictures.save(pictures.draw(true), "dialog wide screen");
    script.key(SDLK_ESCAPE);
    script.settle();
}

void measure(Application & application, Script & script)
{
    gpu::Graphics & graphics = application.graphics();
    for (const auto & [size, scale] : {std::pair(model::Size{2560, 1440}, 1.0f), {model::Size{3840, 2160}, 2.0f}})
    {
        std::array<std::vector<double>, 2> times;
        application.drawToImage(size, scale);
        script.settle();
        for (int round = 0; round < 12; ++round)
        {
            const bool converts = round % 2 == 1;
            graphics.screen().convertImages(converts);
            for (int i = 0; i < 60; ++i)
            {
                const double start = now();
                (void)graphics.draw(size, [&] { application.ui().context().Render(); });
                graphics.screen().waitForFrame();
                if (i >= 10)
                    times[converts].push_back(now() - start);
            }
        }
        for (std::vector<double> & list : times)
            std::ranges::sort(list);
        const auto at = [&](size_t which, size_t percent) { return times[which][times[which].size() * percent / 100]; };
        std::printf("%d x %d, one frame: median %.3f ms without and %.3f ms with the conversion, 95 %% %.3f and %.3f ms\n", size.width, size.height,
            at(0, 50), at(1, 50), at(0, 95), at(1, 95));
    }
}
}

int runScreenColourCheck(Application & application, Script & script, ScreenColours & screen, const std::filesystem::path & folder)
{
    std::filesystem::create_directories(folder);
    printScreen(application.window());
    const ScreenConversion conversion = chooseConversion(screen, ScreenChoice::Automatic);
    if (!conversion.matrix)
    {
        std::printf("The screen of the check needs no conversion\n");
        return 1;
    }
    Report report;
    Pictures pictures(application, script, report, folder, *conversion.matrix);
    pictures.compare("gallery");
    checkChoice(application, script, report, pictures, screen);
    script.goToFirstPhoto();
    script.key(SDLK_RETURN);
    script.waitUntil([&] { return !application.isInGallery() && application.editor().document(); });
    application.drawToImage(model::Size{1600, 900});
    script.settle();
    application.editor().set(model::ParamId::exposure, 2.0f);
    application.editor().set(model::ParamId::saturation, 60.0f);
    script.settle();
    pictures.compare("strong colours");
    script.key(SDLK_Y, SDL_KMOD_LSHIFT);
    script.settle();
    script.runFor(300);
    pictures.compare("comparison slider");
    script.key(SDLK_ESCAPE);
    script.key(SDLK_J);
    script.settle();
    pictures.compare("clipping marks");
    script.key(SDLK_J);
    script.key(SDLK_E, SDL_KMOD_LCTRL);
    script.settle();
    pictures.compare("dialog over the photo", 50.0);
    script.key(SDLK_ESCAPE);
    application.editor().resetAll();
    script.settle();
    measure(application, script);
    showPatches(application, script, folder);
    pictures.compare("patches");
    printPatches(application, script, report, pictures, *conversion.matrix);
    application.graphics().screen().convertImages(false);
    application.drawToImage(std::nullopt);
    return report.finish();
}
}
