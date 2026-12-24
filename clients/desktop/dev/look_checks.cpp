#include "dev/script.h"

#include <algorithm>
#include <filesystem>
#include <format>
#include "dev/report.h"

namespace desktop::dev
{
namespace
{
/// The dialogs about looks as a person uses them.
class LookWindow
{
public:
    LookWindow(Application & application, Script & script) : m_application(application), m_script(script) {}

    Rml::Element * find(const std::string & selector) const { return m_application.dialogs().document().QuerySelector(selector); }
    std::string title() const
    {
        return m_application.dialogs().isDialog() ? find(".dialog-title")->GetInnerRML() : std::string();
    }
    void click(const std::string & selector)
    {
        m_script.click(m_script.middleOf(find(selector)));
        m_script.settle();
    }
    void openProfiles()
    {
        m_script.click(m_script.middleOf(m_script.find(".control[param=\"profile\"] .opener")));
        m_script.settle();
    }
    void clickLast() { click("#menu > div:nth-last-child(2) button"); }
    /// Until photos can be used. False when they cannot.
    bool waitForSearch()
    {
        const bool found = m_script.waitUntil([&] {
            const Rml::Element * start = find(".dialog-buttons .default");
            return title() == m_application.texts()("look.title") && start && !start->IsClassSet("off");
        });
        m_script.settle();
        return found;
    }
    /// With its two pictures.
    bool waitForResult()
    {
        const bool learned = m_script.waitUntil([&] {
            return title().contains(m_application.texts()("look.result_title", {{"name", ""}}));
        }, 180000.0);
        const bool shown = learned && m_script.waitUntil([&] {
            return find("#upper-picture:not(.empty)") && find("#lower-picture:not(.empty)");
        }, 30000.0);
        m_script.settle();
        return shown;
    }
    /// The button of a setting. False when it is not there.
    bool pressField(const char * text)
    {
        for (int field = 0; const Rml::Element * label = find(std::format(".setting[field=\"{}\"] .setting-label", field)); ++field)
            if (label->GetInnerRML() == m_application.texts()(text))
            {
                click(std::format(".setting[field=\"{}\"] .tool", field));
                return true;
            }
        return false;
    }
    /// With a look in it.
    bool openList()
    {
        m_script.key(SDLK_COMMA, SDL_KMOD_LCTRL);
        m_script.settle();
        pressField("look.own");
        const bool opened = m_script.waitUntil([&] { return title() == m_application.texts()("look.own"); });
        m_script.settle();
        return opened && find(".setting .opener");
    }
    void deleteLook()
    {
        click(".dialog-buttons > div:first-child button");
        m_script.waitUntil([&] { return title() == m_application.texts()("look.own"); });
        m_script.settle();
    }
private:
    Application & m_application;
    Script & m_script;
};
}

void checkLooks(Application & application, Script & script, Report & report)
{
    LookWindow window(application, script);
    const std::vector<GalleryPhoto> & photos = application.gallery().photos();
    const auto photo = std::ranges::find_if(photos, [&](const GalleryPhoto & listed) {
        return listed.stamp.size > 1'000'000 && listed.stamp.path.parent_path() == application.gallery().folder();
    });
    if (photo == photos.end())
        return report.check("there is a photo to learn from", false);
    application.open(std::filesystem::path(photo->stamp.path));
    script.waitUntil([&] { return !application.isInGallery() && application.editor().document(); });
    script.settle();
    window.openProfiles();
    window.clickLast();
    const bool can_learn = window.waitForSearch();
    report.check("the profile menu leads to the photos of the camera", can_learn, window.title());
    if (!can_learn)
        return;
    script.key(SDLK_RETURN);
    report.check("the result shows the picture of the camera and the new look", window.waitForResult(), window.title());
    script.key(SDLK_ESCAPE);
    script.settle();
    report.check("a look that was kept is in the list", !application.dialogs().isOpen() && window.openList(), window.title());
    window.click(".setting .opener");
    window.click("#menu > div:first-child button");
    report.check("it can be used for new photos", script.waitUntil([&] {
        const Rml::Element * state = window.find(".setting .opener .chosen");
        return application.dialogs().isDialog() && state && state->GetInnerRML() == application.texts()("look.in_use");
    }));
    script.settle();
    script.runFor(600); // so that it is not a double click
    window.click(".setting .opener");
    window.clickLast();
    window.deleteLook();
    report.check("it can be deleted", !window.find(".setting .opener"), window.title());
    script.key(SDLK_ESCAPE);
    script.key(SDLK_G);
    script.settle();
}

void showLooks(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save)
{
    LookWindow window(application, script);
    window.openProfiles();
    save("look_menu_" + name);
    window.clickLast();
    window.waitForSearch();
    save("look_photos_" + name);
    script.key(SDLK_RETURN);
    script.runFor(3000);
    save("look_running_" + name);
    window.waitForResult();
    save("look_result_" + name);
    if (window.pressField("look.left_out"))
    {
        save("look_left_out_" + name);
        script.key(SDLK_ESCAPE);
        window.waitForResult();
    }
    script.key(SDLK_ESCAPE);
    save("look_kept_" + name);
    window.openList();
    save("look_list_" + name);
    window.click(".setting .opener");
    save("look_choices_" + name);
    window.clickLast();
    save("look_delete_" + name);
    window.deleteLook();
    save("look_deleted_" + name);
    script.key(SDLK_ESCAPE);
    application.editor().dismissNotice();
    script.settle();
}
}
