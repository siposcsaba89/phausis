#include "app/screen_colour_tasks.h"

#include <utility>
#include <common/settings.h>
#include <core/file_system.h>
#include <log/log.h>
#include "logic/log_error.h"

namespace desktop
{
namespace
{
struct ChoiceTexts
{
    ScreenChoice choice;
    const char * name;
    const char * note;
};
constexpr ChoiceTexts CHOICES[] = {{ScreenChoice::Automatic, "screen.automatic", "screen.automatic_note"},
    {ScreenChoice::Standard, "screen.standard", "screen.standard_note"}, {ScreenChoice::Wide, "screen.wide", "screen.wide_note"}};

const char * nameOf(ScreenSource source)
{
    switch (source)
    {
    case ScreenSource::Standard: break;
    case ScreenSource::Managed: return "Windows";
    case ScreenSource::Profile: return "a profile";
    case ScreenSource::OwnData: return "the data of the screen";
    case ScreenSource::Assumed: return "an assumption";
    }
    return "sRGB";
}

std::string textOf(const Texts & texts, ScreenSource source, const ScreenColours & screen)
{
    switch (source)
    {
    case ScreenSource::Standard: break;
    case ScreenSource::Managed: return texts("screen.found_managed");
    case ScreenSource::Profile: return texts("screen.found_profile", {{"name", screen.profile_name}});
    case ScreenSource::OwnData: return texts("screen.found_wide");
    case ScreenSource::Assumed: return texts("screen.found_nothing");
    }
    return texts("screen.found_standard");
}
}

ScreenColourTasks::ScreenColourTasks(SDL_Window * window, gpu::Graphics & graphics, Dialogs & dialogs, Options options) :
    m_window(window), m_graphics(graphics), m_dialogs(dialogs), m_options(std::move(options)), m_screen(m_options.read(window))
{
    core::DiskFileSystem disk;
    if (auto settings = common::readSettings(disk, m_options.settings_file))
        m_choices = std::move(settings->screen_colours);
    apply();
}

void ScreenColourTasks::addActions(Actions & actions)
{
    actions.add("screen_colours", {[this] { ask(); }});
}

void ScreenColourTasks::handle(const SDL_Event & event)
{
    switch (event.type)
    {
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
    case SDL_EVENT_WINDOW_ICCPROF_CHANGED:
    case SDL_EVENT_WINDOW_HDR_STATE_CHANGED:
    case SDL_EVENT_WINDOW_FOCUS_GAINED: break; // SDL does not tell about every switch in the settings of Windows
    default: return;
    }
    ScreenColours now = m_options.read(m_window);
    if (now == m_screen)
        return;
    m_screen = std::move(now);
    apply();
    m_options.on_change();
}

ScreenChoice ScreenColourTasks::choice() const
{
    if (m_options.choice)
        return *m_options.choice;
    const auto found = m_choices.find(m_screen.id);
    return found == m_choices.end() ? ScreenChoice::Automatic :
        findScreenChoice(found->second).value_or(ScreenChoice::Automatic);
}

void ScreenColourTasks::choose(ScreenChoice choice)
{
    m_options.choice.reset();
    if (choice == ScreenChoice::Automatic)
        m_choices.erase(m_screen.id);
    else
        m_choices[m_screen.id] = nameOf(choice);
    apply();
    m_options.on_change();
    core::DiskFileSystem disk;
    const auto written = common::changeSettings(disk, m_options.settings_file, [this](common::Settings & settings) {
        settings.screen_colours = m_choices;
        return model::Result<void>();
    });
    if (!written)
        logError("The settings were not saved", written.error());
}

void ScreenColourTasks::apply()
{
    const ScreenConversion conversion = chooseConversion(m_screen, choice());
    logging::info("Colours of the screen: choice {}, from {}{}", nameOf(choice()), nameOf(conversion.source),
        conversion.matrix ? ", converted" : "");
    const std::optional<ScreenMatrix> & matrix = conversion.matrix;
    if (matrix == m_matrix)
        return;
    if (const auto done = m_graphics.convertColours(matrix); done)
        m_matrix = matrix;
    else
        logError("The colours cannot be converted for this screen", done.error());
}

void ScreenColourTasks::ask()
{
    m_dialogs.show([this](const Texts & texts) { return describe(texts); });
    m_options.on_change();
}

DialogContent ScreenColourTasks::describe(const Texts & texts)
{
    const auto close = [this] {
        m_dialogs.close();
        m_options.on_change();
    };
    const ScreenChoice chosen = choice();
    const ScreenSource source = chooseConversion(m_screen, chosen == ScreenChoice::Standard ? ScreenChoice::Automatic : chosen).source;
    DialogContent content{.title = texts("screen.title"), .lines = {textOf(texts, source, m_screen)}};
    content.buttons = {{.label = texts("button.close"), .action = close, .is_default = true}};
    content.cancel = close;
    if (source == ScreenSource::Managed)
        return content;
    content.lines.push_back(texts("screen.compare"));
    content.lines.push_back(texts("screen.other_programs"));
    const ChoiceTexts & now = CHOICES[size_t(chosen)];
    content.fields = {{.label = texts("screen.colours"), .note = texts(now.note), .choice = texts(now.name), .list = [this, chosen, &texts] {
        std::vector<MenuItem> items;
        for (const ChoiceTexts & item : CHOICES)
            items.push_back({.label = texts(item.name), .action = [this, choice = item.choice] { choose(choice); },
                .is_chosen = item.choice == chosen});
        return items;
    }}};
    return content;
}
}
