#include "dev/script.h"

#include <algorithm>
#include <chrono>
#include <format>
#include "dev/report.h"
#include "logic/messages.h"

namespace desktop::dev
{
namespace
{
bool hasBadge(Script & script)
{
    Rml::Element * badge = script.find(".badge.before");
    return badge && badge->IsVisible(true);
}

model::Image photoOf(Application & application, Script & script)
{
    script.settle();
    script.runFor(300);
    const model::Image window = application.graphics().screen().readImage();
    Rml::Element * photo = script.find("#photo");
    const Rml::Vector2f corner = photo->GetAbsoluteOffset(Rml::BoxArea::Border), size = photo->GetBox().GetSize();
    model::Image part{{int(size.x), int(size.y) / 2}, window.format, {}};
    for (int y = int(size.y) / 4; y < int(size.y) / 4 + part.size.height; ++y)
    {
        const auto row = window.pixels.begin() + ((int(corner.y) + y) * ptrdiff_t(window.size.width) + int(corner.x)) * 4;
        part.pixels.insert(part.pixels.end(), row, row + ptrdiff_t(part.size.width) * 4);
    }
    return part;
}

double switchTime(Application & application, Script & script)
{
    const auto start = std::chrono::steady_clock::now();
    const uint64_t asked = application.requestedPicture();
    script.key(SDLK_Y);
    script.waitUntil([&] { return application.requestedPicture() > asked &&
        application.shownPicture() == application.requestedPicture(); });
    application.graphics().screen().waitForFrame();
    const double time = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    script.settle();
    return time;
}
}

void checkBefore(Application & application, Script & script, Report & report)
{
    Editor & editor = application.editor();
    const auto history = [&] { return editor.document()->history().position(); };
    application.drawToImage(model::Size{1600, 900});
    editor.resetAll();
    script.settle();
    script.key(SDLK_Y);
    script.settle();
    report.check("without edits there is nothing to compare", !hasBadge(script) &&
        script.find(".zoombar .compare")->IsClassSet("off"));

    editor.set(model::ParamId::exposure, 1.0f);
    editor.set(model::ParamId::crop, color::Crop{0.1f, 0.2f, 0.7f, 0.6f});
    script.settle();
    const size_t step = history();
    const model::Image after = photoOf(application, script);
    const model::Size size = application.view().size();
    script.key(SDLK_Y);
    const model::Image before = photoOf(application, script);
    report.check("Y shows the photo before the edits with the same crop, and says so", hasBadge(script) &&
        script.find(".zoombar .compare")->IsClassSet("on") && before.pixels != after.pixels && application.view().size() == size &&
        history() == step && editor.shownState()->tone.exposure == 1.0f);
    script.rest();
    const int frames = application.framesDrawn();
    script.runFor(1000);
    report.check("and then draws nothing", application.framesDrawn() == frames);
    script.key(SDLK_Y);
    report.check("Y goes back to the same picture", photoOf(application, script).pixels == after.pixels && !hasBadge(script));

    script.click(script.middleOf(script.find(".zoombar .compare")));
    script.settle();
    const bool by_button = hasBadge(script);
    script.key(SDLK_ESCAPE);
    script.settle();
    const bool left = !hasBadge(script);
    script.key(SDLK_BACKSLASH);
    script.settle();
    const bool by_backslash = hasBadge(script);
    script.control("exposure")->ScrollIntoView();
    script.settle();
    script.press(script.onThumb("exposure"));
    script.runFor(50);
    const bool moving = !hasBadge(script);
    script.key(SDLK_ESCAPE);
    script.release(script.onThumb("exposure"));
    script.settle();
    report.check("the button and \\ do the same, Escape and a pressed slider go back", by_button && left && by_backslash && moving &&
        history() == step);
    script.key(SDLK_Y);
    script.settle();
    editor.set(model::ParamId::shadows, 30.0f);
    script.settle();
    const bool edited = !hasBadge(script);
    script.key(SDLK_Y);
    script.settle();
    script.key(SDLK_C);
    script.settle();
    report.check("an edit and the crop tool go back too", edited && !hasBadge(script) && application.tool() == Tool::Crop);
    script.key(SDLK_ESCAPE);
    script.settle();

    const auto measure = [&] {
        const double first = switchTime(application, script);
        std::vector<double> others;
        for (int i = 0; i < 9; ++i)
            others.push_back(switchTime(application, script));
        std::ranges::sort(others);
        return std::format("first {:.0f} ms, then {:.0f} ms, at most {:.0f} ms", first, others[4], others.back());
    };
    const auto cropTo = [&](float width) {
        editor.set(model::ParamId::crop, color::Crop{0.1f, 0.2f, width, 0.6f}); // so nothing is ready from before
        script.settle();
    };
    cropTo(0.71f);
    const std::string same_detail = measure();
    editor.set(model::ParamId::noise_reduction, std::string("off"));
    editor.set(model::ParamId::sharpening, 80.0f);
    cropTo(0.72f);
    const std::string other_detail = measure();
    application.drawToImage(std::nullopt);
    script.settle();
    report.check("switching ends with the photo with its edits", !hasBadge(script));
    std::printf("        same noise reduction: %s\n        another one: %s\n", same_detail.c_str(), other_detail.c_str());
    editor.resetAll();
    script.settle();
}

void checkPresets(Application & application, Script & script, Report & report)
{
    Editor & editor = application.editor();
    Dialogs & dialogs = application.dialogs();
    const std::string first = "Check \u0151szi", second = "Check 2";
    for (const std::string & name : {first, second})
        core::deletePreset(application.workspace(), name, nullptr);
    script.settle();
    script.runFor(100);
    const auto openList = [&] {
        script.click(script.middleOf(script.find("#presets-button")));
        script.waitUntil([&] { return dialogs.isMenu(); });
        script.settle();
    };
    const auto choose = [&](const std::string & label) {
        Rml::ElementList items;
        dialogs.document().QuerySelectorAll(items, "#menu button");
        const auto item = std::ranges::find_if(items, [&](Rml::Element * button) {
            return button->QuerySelector(".name")->GetInnerRML() == label;
        });
        if (item != items.end())
            script.click(script.middleOf(*item));
        script.settle();
        return item != items.end();
    };
    const auto waitForEnd = [&] {
        script.waitUntil([&] { return !dialogs.isOpen(); });
        script.settle();
    };
    const auto problem = [&] {
        Rml::Element * element = dialogs.document().QuerySelector(".dialog-problem");
        return element && element->IsVisible(true) ? element->GetInnerRML() : std::string();
    };
    const auto save = [&](const std::string & name) {
        openList();
        choose(application.texts()("preset.save"));
        script.type(name.c_str());
        script.settle();
        script.key(SDLK_RETURN);
    };
    editor.resetAll();
    editor.set(model::ParamId::exposure, 1.0f);
    editor.set(model::ParamId::angle, 3.0f);
    script.settle();
    save(first);
    waitForEnd();
    editor.resetAll();
    script.settle();
    const size_t steps = editor.document()->history().position();
    openList();
    const bool listed = choose(first);
    script.waitUntil([&] { return editor.document()->history().position() > steps; });
    script.settle();
    report.check("a preset is saved and applied as one step with its name, without the angle", listed &&
        editor.document()->history().position() == steps + 1 && editor.shownState()->tone.exposure == 1.0f &&
        editor.shownState()->framing.angle == 0.0f && stepLabel(application.texts(), editor.undoStep()) == "Preset: " + first,
        stepLabel(application.texts(), editor.undoStep()));
    script.key(SDLK_Z, SDL_KMOD_LCTRL);
    script.settle();
    report.check("Ctrl+Z takes it back", editor.shownState()->tone.exposure == 0.0f);

    save(first);
    script.waitUntil([&] { return !problem().empty(); });
    const std::string taken = problem();
    script.key(SDLK_ESCAPE);
    script.settle();
    report.check("a name that is taken asks before it replaces", !taken.empty() && !dialogs.isOpen(), taken);

    const auto change = [&](const char * label) {
        openList();
        choose(application.texts()("preset.manage"));
        script.waitUntil([&] { return dialogs.isDialog(); });
        script.settle();
        script.click(script.middleOf(dialogs.document().QuerySelector(".setting .opener")));
        script.settle();
        choose(application.texts()(label));
    };
    change("menu.rename");
    script.type(second.c_str());
    script.key(SDLK_RETURN);
    script.waitUntil([&] {
        Rml::Element * name = dialogs.document().QuerySelector(".setting-label");
        return name && name->GetInnerRML() == second;
    });
    script.settle();
    const bool renamed = dialogs.document().QuerySelector(".setting-label")->GetInnerRML() == second;
    script.key(SDLK_ESCAPE);
    script.settle();
    change("preset.delete");
    script.click(script.middleOf(dialogs.document().QuerySelector(".dialog-buttons button")));
    waitForEnd();
    script.runFor(100);
    openList();
    const bool is_left = choose(second);
    script.key(SDLK_ESCAPE);
    script.settle();
    report.check("a preset gets another name and is deleted", renamed && !is_left);
}
}
