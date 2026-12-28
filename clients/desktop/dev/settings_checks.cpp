#include "dev/script.h"

#include <algorithm>
#include <array>
#include <format>
#include "dev/report.h"
#include "system/system.h"

namespace desktop::dev
{
namespace
{
/// The settings window as a person uses it.
class Window
{
public:
    Window(Application & application, Script & script) : m_application(application), m_script(script) {}

    Rml::Element * find(const std::string & selector) const
    {
        return m_application.dialogs().document().QuerySelector(selector);
    }
    std::string text(const std::string & selector) const
    {
        const Rml::Element * element = find(selector);
        return element ? element->GetInnerRML() : std::string();
    }
    void click(const std::string & selector) const
    {
        m_script.click(m_script.middleOf(find(selector)));
        m_script.settle();
    }
    void press(SDL_Keycode key, SDL_Keymod modifiers = SDL_KMOD_NONE) const
    {
        m_script.key(key, modifiers);
        m_script.settle();
    }
    void openPage(int page) const { click(std::format(".dialog-tabs > div:nth-child({}) button", page)); }
    void search(const char * text) const
    {
        m_script.type(text);
        m_script.settle();
    }
    /// Of the first action in the list, which comes after a heading.
    std::string key() const { return text(KEY); }
    void catchKey() const { click(KEY); }
private:
    static constexpr const char * KEY = "#list .list-row.current .new";

    Application & m_application;
    Script & m_script;
};
}

void checkSettings(Application & application, Script & script, Report & report)
{
    const Window window(application, script);
    const Texts & texts = application.texts();
    const auto is_open = [&] { return application.dialogs().isDialog() && window.text(".dialog-title") == texts("settings_window.title"); };
    const auto open_tip = [&] { return script.find(".tools:nth-child(1) .tool:nth-of-type(2) .tip")->GetInnerRML(); };
    const auto is_filtered = [&] { return application.actions().state("filter_picked").is_on; };
    // The gallery can still be busy with what the checks before have changed.
    script.waitUntil([&] {
        const int frames = application.framesDrawn();
        script.runFor(1500);
        return application.framesDrawn() == frames;
    });
    script.click(script.middleOf(script.find("#settings-button")));
    script.settle();
    const bool opened = is_open();
    window.press(SDLK_ESCAPE);
    const bool closed = !application.dialogs().isOpen();
    window.press(SDLK_COMMA, SDL_KMOD_LCTRL);
    report.check("the button and Ctrl+, open the settings, and Escape closes them", opened && closed && is_open());
    const auto drawn = [&] {
        std::array<int, size_t(DrawReason::Count)> counts;
        for (size_t i = 0; i < counts.size(); ++i)
            counts[i] = application.reasons().count(DrawReason(i));
        return counts;
    };
    const auto before = drawn();
    script.runFor(1000);
    const auto after = drawn();
    std::string reasons;
    for (size_t i = 0; i < before.size(); ++i)
        if (after[i] != before[i])
            reasons += std::format("{} {} ", after[i] - before[i], nameOf(DrawReason(i)));
    report.check("the open settings draw nothing", reasons.empty(), reasons);

    const std::string tip = open_tip();
    window.openPage(2);
    window.search("only picked");
    window.catchKey();
    window.press(SDLK_ESCAPE);
    report.check("Escape ends only the wait for a key", is_open() && window.key().empty());
    window.catchKey();
    window.press(SDLK_LEFT);
    window.press(SDLK_O, SDL_KMOD_LCTRL);
    report.check("a key that is used names its action", window.text(".dialog-content p").contains(texts("action_name.open_folder")) &&
        window.key().empty(), window.text(".dialog-content p"));
    window.press(SDLK_RETURN);
    report.check("Enter takes it", window.key() == "Ctrl+O" && is_open(), window.key());
    window.press(SDLK_ESCAPE);
    window.press(SDLK_O, SDL_KMOD_LCTRL);
    report.check("the new key works, and the hint of the button has lost it", is_filtered() && !application.dialogs().isOpen() &&
        tip.contains("(Ctrl+O)") && !open_tip().contains("Ctrl"), open_tip());
    window.press(SDLK_O, SDL_KMOD_LCTRL);

    window.press(SDLK_COMMA, SDL_KMOD_LCTRL);
    window.openPage(2);
    window.click(".dialog-buttons div:nth-of-type(2) button");
    window.press(SDLK_RETURN);
    report.check("all keys are reset", !is_filtered() && open_tip() == tip && application.shared().settings.now().keys.empty());
    window.openPage(3);
    report.check("the last page shows the photographers", window.find("#list .list-row.foldable .note") != nullptr);
    window.press(SDLK_ESCAPE);
    report.check("the settings are closed", !application.dialogs().isOpen());
}

int runGraphicsChipCheck(Application & application, Script & script, const std::string & wanted)
{
    const Window window(application, script);
    const Texts & texts = application.texts();
    const auto chosen = [&] { return application.shared().settings.now().graphics_chip; };
    const gpu::DeviceInfo used = application.graphics().device().info();
    const std::vector<gpu::DeviceInfo> chips = application.graphics().choices();
    Report report;
    window.press(SDLK_COMMA, SDL_KMOD_LCTRL);
    int field = 0;
    const auto selector = [&](const char * part) { return std::format(".setting[field=\"{}\"] {}", field, part); };
    while (window.find(selector(".setting-label")) && window.text(selector(".setting-label")) != texts("graphics.title"))
        ++field;
    report.check("the settings have the graphics chip", window.find(selector(".opener")) != nullptr);
    if (!window.find(selector(".opener")))
        return report.finish();
    const auto note = [&] { return window.text(selector(".setting-note")); };
    const auto shown = [&] { return window.text(selector(".chosen")); };
    const auto isThere = [&](const std::string & id) { return std::ranges::contains(chips, id, &gpu::DeviceInfo::id); };
    const gpu::DeviceInfo * automatic = gpu::chooseDevice(chips, {}, !system::hasSparePower());
    const common::GraphicsChip before = chosen();
    report.check("the chosen chip is used, or the best one without it", used.id == (isThere(before.id) ? before.id : automatic->id), used.name);
    report.check("the window says so", shown() == (before.id.empty() ? texts("graphics.automatic") : before.name) &&
        note().contains(used.name) && note().contains(texts("graphics.missing", {{"name", before.name}})) == (!before.id.empty() && !isThere(before.id)),
        shown() + " | " + note());

    window.click(selector(".opener"));
    Rml::ElementList items;
    application.dialogs().document().QuerySelectorAll(items, "#menu > div button");
    const auto item = std::ranges::find_if(items, [&](Rml::Element * element) { return element->GetInnerRML().contains(wanted); });
    report.check("the list has every chip and the automatic choice", items.size() == chips.size() + 1 && item != items.end(), std::format("{} items", items.size()));
    if (item == items.end())
        return report.finish();
    script.click(script.middleOf(*item));
    script.settle();
    const gpu::DeviceInfo * next = gpu::chooseDevice(chips, chosen().id, !system::hasSparePower());
    report.check("another one is used from the next start on", shown().contains(wanted) && application.graphics().device().info().id == used.id &&
        note().contains(texts("graphics.next_start", {{"name", next->name}})) == (next->id != used.id), shown() + " | " + note());
    return report.finish();
}

void showSettings(Application & application, Script & script, const std::string & name,
    const std::function<void(const std::string &)> & save)
{
    const Window window(application, script);
    window.press(SDLK_COMMA, SDL_KMOD_LCTRL);
    save("settings_" + name);
    window.openPage(2);
    save("settings_keys_" + name);
    window.search("a");
    window.catchKey();
    save("settings_catch_" + name);
    window.press(SDLK_Z, SDL_KMOD_LCTRL);
    save("settings_used_" + name);
    window.press(SDLK_ESCAPE);
    window.openPage(3);
    save("settings_about_" + name);
    window.press(SDLK_ESCAPE);
}
}
