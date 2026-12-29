#include <dev/script.h>

#include <format>
#include <core/presets.h>
#include <dev/report.h>

namespace fs = std::filesystem;

namespace desktop::dev
{
int runBackupCheck(Application & application, Script & script, const fs::path & folder)
{
    application.drawToImage(model::Size{1280, 800});
    Report report;
    const Texts & texts = application.texts();
    core::DiskFileSystem disk;
    const fs::path preset = core::defaultPresetFolder() / "Backup check.json";
    const auto write = [&](const char * exposure) {
        return disk.createFolders(preset.parent_path()) && disk.createFolders(folder) &&
            disk.write(preset, std::format(R"({{"format_version": 1, "settings": {{"exposure": {}}}}})", exposure));
    };
    Shared & shared = const_cast<Shared &>(application.shared());
    fs::path chosen = folder;
    shared.choose_folder = [&](const auto &, const auto & answer) { answer(chosen); };
    shared.choose_file = [&](const auto &, const auto &, const auto & answer) { answer(chosen); };

    const auto find = [&](const std::string & selector) { return application.dialogs().document().QuerySelector(selector); };
    const auto text = [&](const std::string & selector) {
        const Rml::Element * element = find(selector);
        return element ? element->GetInnerRML() : std::string();
    };
    const auto waitFor = [&](const char * title) {
        return script.waitUntil([&] { return text(".dialog-title") == texts(title); }, 20000.0);
    };
    const auto save = [&](const char * name) { script.savePicture(folder / (std::string(name) + ".jpg")); };
    const auto press = [&](const char * label) {
        script.key(SDLK_COMMA, SDL_KMOD_LCTRL);
        script.settle();
        for (int field = 0; Rml::Element * title = find(std::format(".setting[field=\"{}\"] .setting-label", field)); ++field)
            if (title->GetInnerRML() == texts(label))
            {
                Rml::Element * button = find(std::format(".setting[field=\"{}\"] button.tool", field));
                button->ScrollIntoView();
                script.settle();
                save("settings");
                script.click(script.middleOf(button));
            }
    };

    shared.settings.change([](common::Settings & settings) { settings.slider_hold = 200; });
    report.check("the check can write its preset", write("1"));
    press("backup.back_up");
    report.check("the backup is written", waitFor("backup.written"), text(".dialog-title"));
    save("written");
    const auto files = disk.fileNames(folder, "PixelLight-backup-");
    chosen = files && files->size() == 1 ? folder / files->front() : folder;
    script.key(SDLK_RETURN);
    script.settle();
    report.check("the preset is another one now", write("2"));
    shared.settings.change([](common::Settings & settings) { settings.slider_hold = 300; });
    press("backup.restore");
    report.check("the content of the backup is shown", script.waitUntil([&] { return find(".switch") != nullptr && text(".dialog-title") ==
        texts("backup.restore"); }, 20000.0), text(".dialog-title"));
    save("question");
    script.click(script.middleOf(find(".switch")));
    script.settle();
    script.key(SDLK_RETURN);
    report.check("the backup is restored", waitFor("backup.restored"), text(".dialog-title"));
    save("restored");
    report.check("the preset came in under a new name", disk.exists(preset.parent_path() / "Backup check (2).json"));
    report.check("the settings came back", shared.settings.now().slider_hold == 200);
    chosen = preset;
    script.key(SDLK_RETURN);
    script.settle();
    press("backup.restore");
    report.check("another file is refused", script.waitUntil([&] { return find(".dialog-title") && !find(".switch") && text(".dialog-title") ==
        texts("backup.restore"); }, 20000.0));
    save("refused");
    script.key(SDLK_ESCAPE);
    script.settle();
    report.check("the dialog is closed", !application.dialogs().isOpen());
    return report.finish();
}
}
