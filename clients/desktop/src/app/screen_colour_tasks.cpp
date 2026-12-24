#include "app/screen_colour_tasks.h"

#include <utility>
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

ScreenColourTasks::ScreenColourTasks(const Shared & shared, SDL_Window * window, gpu::Graphics & graphics,
    std::optional<ScreenChoice> choice, ReadScreen read) :
    m_shared(shared), m_window(window), m_graphics(graphics), m_dialogs(shared.dialogs), m_choice(choice), m_read(std::move(read)),
    m_screen(m_read(window))
{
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
    ScreenColours now = m_read(m_window);
    if (now == m_screen)
        return;
    m_screen = std::move(now);
    apply();
    m_shared.redraw();
}

ScreenChoice ScreenColourTasks::choice() const
{
    if (m_choice)
        return *m_choice;
    const auto & choices = m_shared.settings.now().screen_colours;
    const auto found = choices.find(m_screen.id);
    return found == choices.end() ? ScreenChoice::Automatic :
        findScreenChoice(found->second).value_or(ScreenChoice::Automatic);
}

void ScreenColourTasks::choose(ScreenChoice choice)
{
    m_choice.reset();
    m_shared.settings.change([choice, screen = m_screen.id](common::Settings & settings) {
        if (choice == ScreenChoice::Automatic)
            settings.screen_colours.erase(screen);
        else
            settings.screen_colours[screen] = nameOf(choice);
    });
    apply();
    m_shared.redraw();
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
    m_shared.redraw();
}

DialogContent ScreenColourTasks::describe(const Texts & texts)
{
    const auto close = [this] {
        m_dialogs.close();
        m_shared.redraw();
    };
    DialogContent content{.title = texts("screen.title"), .lines = {textOf(texts, source(), m_screen)}};
    content.buttons = {{.label = texts("button.close"), .action = close, .is_default = true}};
    content.cancel = close;
    if (source() == ScreenSource::Managed)
        return content;
    content.lines.push_back(texts("screen.compare"));
    content.lines.push_back(texts("screen.other_programs"));
    content.fields = {choiceField(texts)};
    return content;
}

std::vector<DialogField> ScreenColourTasks::settings(const Texts & texts)
{
    const ScreenSource found = source();
    DialogField field = found == ScreenSource::Managed ? DialogField() : choiceField(texts);
    field.label = texts("screen.title");
    field.note = textOf(texts, found, m_screen) + (field.note.empty() ? "" : " ") + field.note;
    return {field};
}

ScreenSource ScreenColourTasks::source() const
{
    const ScreenChoice chosen = choice();
    return chooseConversion(m_screen, chosen == ScreenChoice::Standard ? ScreenChoice::Automatic : chosen).source;
}

DialogField ScreenColourTasks::choiceField(const Texts & texts)
{
    const ScreenChoice chosen = choice();
    const ChoiceTexts & now = CHOICES[size_t(chosen)];
    return {.label = texts("screen.colours"), .note = texts(now.note), .choice = texts(now.name), .list = [this, chosen, &texts] {
        std::vector<MenuItem> items;
        for (const ChoiceTexts & item : CHOICES)
            items.push_back({.label = texts(item.name), .action = [this, choice = item.choice] { choose(choice); },
                .is_chosen = item.choice == chosen});
        return items;
    }};
}
}
