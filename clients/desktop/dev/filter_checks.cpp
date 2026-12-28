#include "dev/script.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <core/commands.h>
#include <core/file_system.h>
#include "dev/report.h"

namespace desktop::dev
{
namespace
{
namespace fs = std::filesystem;

class Filtering
{
public:
    Filtering(Application & application, Script & script) : m_application(application), m_script(script) {}

    Gallery & gallery() const { return m_application.gallery(); }
    void click(const char * selector) const
    {
        m_script.click(m_script.middleOf(m_script.find(selector)));
        m_script.settle();
    }
    void clickStar(int star) const
    {
        Rml::Element * stars = m_script.find("#filters stars");
        const Rml::Vector2f corner = stars->GetAbsoluteOffset(Rml::BoxArea::Content);
        const Rml::Vector2f size = stars->GetBox().GetSize();
        m_script.click({corner.x + size.x * (float(star) - 0.5f) / 5.0f, corner.y + size.y * 0.5f});
        m_script.settle();
    }
    void choose(const char * selector, std::initializer_list<size_t> items) const
    {
        click(selector);
        for (const size_t item : items)
        {
            Rml::ElementList all;
            m_application.dialogs().document().QuerySelectorAll(all, "#menu button");
            m_script.click(m_script.middleOf(all.at(item)));
            m_script.settle();
        }
    }
    void press(SDL_Keycode key) const
    {
        m_script.key(key);
        m_script.settle();
    }
    std::string names() const
    {
        std::string text;
        for (const int photo : gallery().shown())
            text += core::toUtf8(gallery().photos()[size_t(photo)].stamp.path.stem());
        return text;
    }
private:
    Application & m_application;
    Script & m_script;
};

void openFolder(Application & application, Script & script, const fs::path & folder)
{
    application.open(folder);
    script.waitUntil([&] {
        return application.gallery().folder() && isSamePath(*application.gallery().folder(), folder) &&
            !application.gallery().isListing();
    });
    script.settle();
}

void writeXmp(const fs::path & file, int rating)
{
    std::ofstream(file) << std::format("<rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\"><rdf:Description "
        "xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\" xmp:Rating=\"{}\"/></rdf:RDF>", rating);
}

void checkXmpFiles(Application & application, Script & script, Report & report, const Filtering & window, const fs::path & folder)
{
    const auto mark = [&](const char * name) {
        return std::ranges::find_if(window.gallery().photos(), [&](const GalleryPhoto & photo) {
            return photo.stamp.path.filename() == name;
        })->mark;
    };
    writeXmp(folder / "c.xmp", 4);
    writeXmp(folder / "d.CR2.xmp", -1);
    script.waitUntil([&] { return mark("c.CR2").rating == 4 && mark("d.CR2").flag == core::Flag::Rejected; });
    script.settle();
    application.gallery().filter({.min_rating = 4});
    script.settle();
    const std::string filtered = window.names();
    application.gallery().filter({});
    application.gallery().sort({SortBy::Rating, true});
    script.settle();
    const std::string sorted = window.names();
    application.gallery().sort({SortBy::Name, false});
    report.check("stars from XMP files appear, also in the filter and the sorting", filtered == "c" && sorted.starts_with("c") &&
        mark("d.CR2").flag == core::Flag::Rejected, filtered + " / " + sorted);

    const model::PhotoId photo{fs::canonical(folder / "b.CR2")};
    core::load(application.workspace(), photo, nullptr);
    script.waitUntil([&] { return application.workspace().find(photo) != nullptr; });
    writeXmp(folder / "b.xmp", 2);
    script.waitUntil([&] { return mark("b.CR2").rating == 2; });
    const core::Document * document = application.workspace().find(photo);
    const bool is_changed = mark("b.CR2").rating == 2 && document && document->mark().rating == 2;
    for (const char * name : {"b.xmp", "c.xmp", "d.CR2.xmp"})
        fs::remove(folder / name);
    const auto has_no_marks = [&] { return mark("b.CR2") == core::Mark() && mark("c.CR2") == core::Mark() && mark("d.CR2") == core::Mark(); };
    script.waitUntil(has_no_marks);
    script.settle();
    report.check("a change of an XMP file is seen, also for a loaded photo, and so is its end", is_changed &&
        has_no_marks() && !fs::exists(folder / "b.CR2.pixellight.json"));
}

void checkFilters(Application & application, Script & script, Report & report, const Filtering & window)
{
    script.goToFirstPhoto();
    window.press(SDLK_4);
    window.press(SDLK_RIGHT);
    window.press(SDLK_2);
    window.press(SDLK_X);
    window.clickStar(2);
    const std::string stars = window.names();
    window.click("#filters .rejected");
    const std::string rejected = window.names();
    window.press(SDLK_1);
    Rml::ElementList texts;
    application.ui().document().QuerySelectorAll(texts, ".photos .empty .strong");
    const bool is_told = std::ranges::any_of(texts, [](Rml::Element * text) { return text->IsVisible(true); });
    report.check("the filter for stars and flags, and a photo that does not fit any more goes", stars == "ab" && rejected == "b" &&
        window.names().empty() && is_told, stars + " / " + rejected + " / " + window.names());
    window.click("#clear-filter");
    const std::string all = window.names();
    window.choose("#filter-more", {1, 1});
    const std::string camera = window.gallery().filter().camera, by_camera = window.names();
    window.choose("#filter-edited", {1});
    report.check("the filter by camera, together with edited", all == "abcd" && !camera.empty() && by_camera == "abcd" &&
        window.names().empty(), camera + ": " + by_camera);
    window.click("#clear-filter");
    window.choose("#sort-list", {2});
    report.check("sorting by stars", window.names().starts_with("ab"), window.names());
    window.choose("#sort-list", {3});
    script.waitUntil([&] { return window.gallery().unmeasured().empty() && application.workspace().jobs().isIdle(); });
    script.settle();
    const auto sharpness = [&](size_t place) { return window.gallery().photos()[size_t(window.gallery().shown()[place])].sharpness; };
    report.check("sorting by sharpness calculates it", sharpness(0) && sharpness(3) && *sharpness(0) >= *sharpness(3) &&
        window.gallery().sorting().descending && !script.find("#sharpness")->IsVisible(true),
        std::format("{} to {}", sharpness(0).value_or(-1), sharpness(3).value_or(-1)));
    window.choose("#sort-list", {1});
}

void checkCatalogue(Application & application, Script & script, Report & report, const Filtering & window, const fs::path & folder)
{
    const fs::path other = folder.parent_path() / "filter check 2";
    fs::create_directories(other);
    fs::rename(folder / "d.CR2", other / "d.CR2");
    std::ofstream(folder / "c.CR2.pixellight.json") << std::ifstream(folder / "a.CR2.pixellight.json").rdbuf();
    script.waitUntil([&] {
        return window.names() == "abc" && window.gallery().photos()[size_t(window.gallery().shown().back())].mark.rating == 4;
    });
    report.check("a rating from another program appears", window.names() == "abc" &&
        window.gallery().photos()[size_t(window.gallery().shown().back())].mark.rating == 4, window.names());
    openFolder(application, script, other);
    const auto sharpness = window.gallery().photos().front().sharpness;
    report.check("a photo that another program has moved keeps its sharpness", window.names() == "d" && sharpness.has_value());
    application.gallery().search("c.cr2");
    window.click("#show-all");
    script.waitUntil([&] { return !window.gallery().isListing(); });
    script.settle();
    const auto isFound = [&] {
        return std::ranges::any_of(window.gallery().shown(), [&](int photo) {
            return window.gallery().photos()[size_t(photo)].stamp.path == folder / "c.CR2";
        });
    };
    const bool is_found = isFound() && !window.names().contains("d");
    application.gallery().search({});
    script.settle();
    const size_t before = window.gallery().count();
    script.waitUntil([&] { return application.workspace().unsavedPhotos().empty(); });
    openFolder(application, script, other);
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    window.click("#show-all");
    script.waitUntil([&] { return !window.gallery().isListing() && window.gallery().count() < before; });
    script.settle();
    report.check("all photos: the search finds one in another folder, and a folder that is gone goes", is_found && !isFound() &&
        window.gallery().showsAll(), std::format("{} photos, then {}", before, window.gallery().count()));
    window.click("#filters .choices button");
    report.check("back to the folder", !window.gallery().showsAll() && window.names() == "d");
}

void checkRoom(Application & application, Script & script, Report & report, const Filtering & window)
{
    const auto leftOf = [](Rml::Element * element) { return element->GetAbsoluteOffset(Rml::BoxArea::Border).x; };
    const auto rightOf = [&](Rml::Element * element) { return leftOf(element) + element->GetBox().GetSize(Rml::BoxArea::Border).x; };
    core::PhotoFilter filter{.min_rating = 1, .camera = "Canon EOS 5D Mark IV", .lens = "EF100-400mm f/4.5-5.6L IS II USM", .min_iso = 100};
    application.gallery().filter(filter);
    application.gallery().sort({SortBy::Sharpness, true});
    for (const size_t language : {1, 2})
    {
        window.choose("#language-button", {language});
        std::string problems;
        for (const bool with_info : {false, true})
        {
            for (int width = 820; width <= 1640; width += 40)
            {
                SDL_SetWindowSize(application.window(), width, 520);
                SDL_SyncWindow(application.window());
                script.settle();
                Rml::Element * bar = script.find("#filters");
                bool fits = bar->GetBox().GetSize(Rml::BoxArea::Border).y < 130.0f;
                for (int i = 0; i < bar->GetNumChildren(); ++i)
                    fits &= rightOf(bar->GetChild(i)) <= rightOf(bar);
                fits &= rightOf(script.find(".sorting")) <= leftOf(script.find(".size")) &&
                    rightOf(script.find(".size")) <= rightOf(script.find(".footer")) &&
                    script.find("#sort-list .chosen")->GetBox().GetSize().x > 20.0f;
                if (!fits)
                    problems += std::format("{}{} ({} of {} px, sorting to {}, size from {} to {} of {}) ", width, with_info ? " with the photo data" : "",
                        bar->GetBox().GetSize(Rml::BoxArea::Border).y, bar->GetBox().GetSize(Rml::BoxArea::Border).x,
                        rightOf(script.find(".sorting")), leftOf(script.find(".size")), rightOf(script.find(".size")), rightOf(script.find(".footer")));
            }
            application.explorer().toggleInfo();
            script.settle();
        }
        report.check(std::format("the filter and the bottom bar have room, {}", language == 1 ? "English" : "Hungarian"), problems.empty(), problems);
    }
    SDL_SetWindowSize(application.window(), 900, 500);
    SDL_SyncWindow(application.window());
    application.gallery().filter({});
    script.settle();
    window.choose("#language-button", {1});
}
}

void checkFilterBar(Application & application, Script & script, Report & report)
{
    const fs::path root = *application.gallery().folder();
    const fs::path folder = root / "filter check";
    const PhotoSort sorting = application.gallery().sorting();
    std::error_code ignored;
    for (const char * name : {"filter check", "filter check 2"})
        fs::remove_all(root / name, ignored);
    std::vector<fs::path> sources;
    for (const GalleryPhoto & photo : application.gallery().photos())
        if (photo.stamp.size > 1'000'000 && !photo.is_gone && photo.details && !photo.details->camera.empty())
            sources.push_back(photo.stamp.path);
    fs::create_directories(folder);
    for (const char * name : {"a.CR2", "b.CR2", "c.CR2", "d.CR2"})
        fs::copy_file(sources.front(), folder / name);
    openFolder(application, script, folder);
    application.gallery().sort({SortBy::Name, false});
    script.settle();
    const Filtering window(application, script);
    checkXmpFiles(application, script, report, window, folder);
    checkFilters(application, script, report, window);
    script.waitUntil([&] { return application.workspace().unsavedPhotos().empty(); });
    checkCatalogue(application, script, report, window, folder);
    checkRoom(application, script, report, window);
    script.waitUntil([&] { return application.workspace().unsavedPhotos().empty(); });
    openFolder(application, script, root);
    application.gallery().sort(sorting);
    for (const char * name : {"filter check", "filter check 2"})
        fs::remove_all(root / name, ignored);
}
}
