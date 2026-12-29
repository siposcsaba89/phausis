#include "dev/script.h"

#include <algorithm>
#include <format>
#include <core/file_system.h>
#include "dev/report.h"

namespace desktop::dev
{
namespace
{
namespace fs = std::filesystem;

class Marking
{
public:
    Marking(Application & application, Script & script) : m_application(application), m_script(script) {}

    Gallery & gallery() const { return m_application.gallery(); }
    int at(int position) const { return gallery().shown().at(size_t(position)); }
    Rml::Element * card(int position) const { return m_application.ui().gallery().elementOf(at(position)); }
    void press(SDL_Keycode key, SDL_Keymod modifiers = SDL_KMOD_NONE) const
    {
        m_script.key(key, modifiers);
        m_script.settle();
    }
    void clickStar(Rml::Element * stars, int star, bool twice = false) const
    {
        const Rml::Vector2f corner = stars->GetAbsoluteOffset(Rml::BoxArea::Content);
        const Rml::Vector2f size = stars->GetBox().GetSize();
        const model::Point place{corner.x + size.x * (float(star) - 0.5f) / 5.0f, corner.y + size.y * 0.5f};
        m_script.move(place);
        m_script.settle();
        if (twice)
            m_script.doubleClick(place);
        else
            m_script.click(place);
        m_script.settle();
    }
    /// Such as "3p 0- 5x": the stars and the flag of each photo.
    std::string marks() const
    {
        std::string text;
        for (const int photo : gallery().shown())
        {
            const core::Mark & mark = gallery().photos()[size_t(photo)].mark;
            text += std::format("{}{}{}", text.empty() ? "" : " ", mark.rating,
                mark.flag == core::Flag::Picked ? 'p' : mark.flag == core::Flag::Rejected ? 'x' : '-');
        }
        return text;
    }
    Rml::ElementList menu() const
    {
        Rml::ElementList all;
        m_application.dialogs().document().QuerySelectorAll(all, "#menu button");
        return all;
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

void checkGivingMarks(Application & application, Script & script, Report & report, const Marking & window)
{
    script.goToFirstPhoto();
    window.press(SDLK_3);
    window.press(SDLK_P);
    window.press(SDLK_RIGHT);
    window.press(SDLK_RIGHT, SDL_KMOD_LSHIFT);
    window.press(SDLK_X);
    window.press(SDLK_KP_5);
    report.check("keys give stars and flags to the current photo and to several", window.marks() == "3p 5x 5x 0-",
        window.marks());
    report.check("the tiles show them", window.card(0)->IsClassSet("picked") && window.card(1)->IsClassSet("rejected") &&
        window.card(0)->QuerySelector("stars")->GetAttribute<int>("rating", 0) == 3 && window.card(0)->IsClassSet("rated"));
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    const std::string one_back = window.marks();
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    const std::string two_back = window.marks();
    window.press(SDLK_Y, SDL_KMOD_LCTRL);
    window.press(SDLK_Y, SDL_KMOD_LCTRL);
    report.check("Ctrl+Z takes them back for all photos at once, and Ctrl+Y repeats them", one_back == "3p 0x 0x 0-" &&
        two_back == "3p 0- 0- 0-" && window.marks() == "3p 5x 5x 0-", one_back + " / " + two_back);

    window.clickStar(window.card(3)->QuerySelector("stars"), 2);
    const std::string other = window.marks();
    window.clickStar(window.card(1)->QuerySelector("stars"), 4);
    const std::string selected = window.marks();
    window.clickStar(window.card(3)->QuerySelector("stars"), 2);
    report.check("a click on the stars of a tile rates that photo, or all when it is selected", other == "3p 5x 5x 2-" &&
        selected == "3p 4x 4x 2-" && window.marks() == "3p 4x 4x 0-" && application.isInGallery() &&
        window.gallery().selectedCount() == 2, other + " / " + selected + " / " + window.marks());

    window.clickStar(window.card(3)->QuerySelector("stars"), 4, true);
    report.check("a double-click on a star rates once and opens nothing", window.marks() == "3p 4x 4x 4-" && application.isInGallery(),
        window.marks());
    window.press(SDLK_Z, SDL_KMOD_LCTRL);

    script.rightClick(script.middleOf(window.card(1)));
    script.settle();
    script.click(script.middleOf(script.menuItem("menu.no_flag")));
    script.settle();
    script.rightClick(script.middleOf(window.card(1)));
    script.settle();
    script.click(script.middleOf(script.menuItem("menu.stars")));
    script.settle();
    const size_t ratings = window.menu().size();
    script.click(script.middleOf(window.menu().at(4)));
    script.settle();
    report.check("the menu does the same", ratings == 6 && window.marks() == "3p 1- 1- 0-", window.marks());
}

void checkMarksInDataPanel(Application & application, Script & script, Report & report, const Marking & window)
{
    application.explorer().toggleInfo();
    script.goToFirstPhoto();
    Rml::Element * stars = script.find("#info stars");
    const bool shown = stars->IsVisible(true) && stars->GetAttribute<int>("rating", -1) == 3 &&
        script.find("#info .pick")->IsClassSet("on");
    window.clickStar(stars, 2, true);
    script.click(script.middleOf(script.find("#info .reject")));
    script.settle();
    report.check("the photo data show stars and flag, and change them", shown && window.marks().starts_with("2x"), window.marks());
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    application.explorer().toggleInfo();
    script.settle();
}

void checkMarksInEditor(Application & application, Script & script, Report & report, const Marking & window)
{
    const auto leftOf = [&](const char * selector) {
        return script.find(selector)->GetAbsoluteOffset(Rml::BoxArea::Border).x;
    };
    script.goToFirstPhoto();
    window.press(SDLK_RETURN);
    script.waitUntil([&] { return !application.isInGallery(); });
    script.settle();
    const auto rating = [&] { return script.find("#stars")->GetAttribute<int>("rating", -1); };
    const bool shown = rating() == 3 && script.find(".zoombar .pick")->IsClassSet("on");
    window.press(SDLK_1);
    const int by_key = rating();
    window.clickStar(script.find("#stars"), 5);
    script.click(script.middleOf(script.find(".zoombar .reject")));
    script.settle();
    report.check("the editor shows stars and flag, and changes them", shown && by_key == 1 && rating() == 5 &&
        window.marks().starts_with("5x") && script.find(".zoombar .reject")->IsClassSet("on"), window.marks());
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    const std::string after_undo = window.marks();
    std::string problems;
    for (int width = 820; width <= 1640; width += 60)
    {
        SDL_SetWindowSize(application.window(), width, 520);
        SDL_SyncWindow(application.window());
        script.settle();
        if (leftOf(".zoombar") < leftOf(".canvas") + 8.0f)
            problems += std::format("{} ", width);
    }
    SDL_SetWindowSize(application.window(), 900, 500);
    SDL_SyncWindow(application.window());
    window.press(SDLK_G);
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    report.check("Ctrl+Z in the editor is only for the edit, in the gallery it takes back the flag",
        after_undo.starts_with("5x") && window.marks().starts_with("5p"), after_undo + " / " + window.marks());
    report.check("the bar below the photo has room", problems.empty(), problems);
}
}

void checkMarks(Application & application, Script & script, Report & report)
{
    const fs::path root = *application.gallery().folder();
    const fs::path folder = root / "mark check";
    const PhotoSort sorting = application.gallery().sorting();
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    const fs::path source = std::ranges::find_if(application.gallery().photos(), [&](const GalleryPhoto & photo) {
        return photo.stamp.size > 1'000'000 && !photo.is_gone;
    })->stamp.path;
    fs::create_directories(folder);
    for (const char * name : {"a.CR2", "b.CR2", "c.CR2", "d.CR2"})
        fs::copy_file(source, folder / name);
    SDL_SetWindowSize(application.window(), 900, 700);
    SDL_SyncWindow(application.window());
    openFolder(application, script, folder);
    application.gallery().sort({SortBy::Name, false});
    script.settle();
    const Marking window(application, script);
    checkGivingMarks(application, script, report, window);
    checkMarksInDataPanel(application, script, report, window);
    checkMarksInEditor(application, script, report, window);
    script.waitUntil([&] { return application.workspace().unsavedPhotos().empty(); });
    openFolder(application, script, root);
    application.gallery().sort(sorting);
    fs::remove_all(folder, ignored);
}
}
