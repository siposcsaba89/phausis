#include <dev/script.h>

#include <format>
#include <dev/report.h>
#include <dev/update_answers.h>

namespace desktop::dev
{
int runUpdateCheck(Application & application, Script & script, UpdateAnswers & answers)
{
    Report report;
    const Texts & texts = application.texts();
    common::SettingsStore & settings = application.shared().settings;
    const auto updates = [&] { return settings.now().updates; };
    const auto banner = [&] {
        const Rml::Element * element = script.find(".notice.question p");
        return element ? element->GetInnerRML() : std::string();
    };
    const auto pressBanner = [&](int button) {
        script.click(script.middleOf(script.find(std::format(".notice.question button:nth-of-type({})", button))));
        script.settle();
    };
    const auto answer = [&](model::Result<std::string> next, std::chrono::milliseconds delay = {}) {
        const std::lock_guard lock(answers.mutex);
        answers.next = std::move(next);
        answers.delay = delay;
    };
    const auto lookAgain = [&] {
        settings.change([](common::Settings & changed) { changed.updates.last_check_unix_time = 0; });
        application.shared().redraw();
        script.runFor(300);
    };
    const auto list = [](const char * version) {
        return std::format(R"({{"format": 1, "beta": {{"linux": {{"version": "{}", "page": "https://github.com/a"}}}}}})", version);
    };
    const auto field = [&](const char * label, const std::string & part) -> Rml::Element * {
        for (int i = 0; Rml::Element * element = application.dialogs().document().QuerySelector(std::format(".setting[field=\"{}\"]", i)); ++i)
            if (const Rml::Element * text = element->QuerySelector(".setting-label"); text && text->GetInnerRML() == texts(label))
                return element->QuerySelector(part);
        return nullptr;
    };
    const auto note = [&] {
        const Rml::Element * element = field("updates.version", ".setting-note");
        return element ? element->GetInnerRML() : std::string();
    };
    const auto pressField = [&](const char * label, const char * part) {
        field(label, part)->ScrollIntoView(false);
        script.settle();
        script.click(script.middleOf(field(label, part)));
        script.runFor(300);
    };

    application.drawToImage(model::Size{1400, 900});
    script.settle();
    report.check("the question comes by itself", script.waitUntil([&] { return !banner().empty(); }) && banner() == texts("updates.question"), banner());
    script.savePicture(core::applicationDataFolder() / "update_question.jpg");
    script.runFor(500);
    report.check("nothing is asked before the answer", answers.asked == 0 && !application.dialogs().isOpen());

    script.key(SDLK_COMMA, SDL_KMOD_LCTRL);
    script.settle();
    report.check("the settings have the switch and the button", field("updates.allow", ".switch") && field("updates.version", ".tool"));
    answer(std::unexpected(model::Error{model::ErrorCode::Unsupported, "no curl"}));
    pressField("updates.version", ".tool");
    report.check("without curl the settings say so", note() == texts("updates.no_curl"), note());
    answer(list("1.0.0-beta.2"));
    pressField("updates.version", ".tool");
    report.check("there is nothing newer", note() == texts("updates.newest") && answers.asked == 2, note());
    script.savePicture(core::applicationDataFolder() / "update_settings.jpg");
    script.key(SDLK_ESCAPE);
    script.settle();

    pressBanner(1);
    report.check("Yes is kept, and today was already asked", updates().is_allowed == true && banner().empty() && answers.asked == 2);
    answer("<html>");
    lookAgain();
    report.check("a failure is silent", answers.asked == 3 && banner().empty() && !application.editor().notice());
    answer(list("1.0.0-beta.10"));
    lookAgain();
    report.check("a newer version is told", answers.asked == 4 && banner() == texts("updates.found", {{"version", "1.0.0-beta.10"}}), banner());
    script.savePicture(core::applicationDataFolder() / "update_found.jpg");
    pressBanner(2);
    lookAgain();
    report.check("a skipped version does not come again", answers.asked == 5 && banner().empty() && updates().skipped_version == "1.0.0-beta.10");
    answer(list("1.0.0-beta.11"));
    lookAgain();
    report.check("but the next one does", banner() == texts("updates.found", {{"version", "1.0.0-beta.11"}}), banner());

    script.key(SDLK_COMMA, SDL_KMOD_LCTRL);
    script.settle();
    pressField("updates.allow", ".switch");
    script.key(SDLK_ESCAPE);
    script.settle();
    const int before = answers.asked;
    lookAgain();
    report.check("the switch ends it", updates().is_allowed == false && banner().empty() && answers.asked == before);

    answer(list("1.0.0-beta.12"), std::chrono::seconds(30));
    settings.change([](common::Settings & changed) { changed.updates.is_allowed = true; });
    lookAgain();
    report.check("the end does not wait for a slow answer, see the times below", answers.asked == before + 1);
    return report.finish();
}
}
