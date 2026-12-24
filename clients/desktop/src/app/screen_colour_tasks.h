#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <SDL3/SDL_events.h>
#include "app/dialogs.h"
#include "gpu/graphics.h"
#include "logic/actions.h"
#include "logic/screen_matrix.h"

namespace desktop
{
using ReadScreen = std::function<ScreenColours(SDL_Window *)>;

/// Keeps the colours of the window right for its screen, with the dialog for it. The user's choice is kept for each screen.
/// Belongs to the main thread and must end before all it was given.
class ScreenColourTasks
{
public:
    struct Options
    {
        std::filesystem::path settings_file;
        std::optional<ScreenChoice> choice; /// instead of the one in the file, until the user chooses
        ReadScreen read;
        std::function<void()> on_change; /// the window must be drawn again
    };

    ScreenColourTasks(SDL_Window * window, gpu::Graphics & graphics, Dialogs & dialogs, Options options);
    ScreenColourTasks(const ScreenColourTasks &) = delete;
    ScreenColourTasks & operator=(const ScreenColourTasks &) = delete;

    void addActions(Actions & actions);
    /// Looks at the screen again when it can be another one, or can have other colours.
    void handle(const SDL_Event & event);
private:
    ScreenChoice choice() const;
    void choose(ScreenChoice choice);
    void apply();
    void ask();
    DialogContent describe(const Texts & texts);

    SDL_Window * m_window;
    gpu::Graphics & m_graphics;
    Dialogs & m_dialogs;
    Options m_options;
    std::map<std::string, std::string> m_choices; /// names of choices, for the id of each screen
    ScreenColours m_screen;
    std::optional<ScreenMatrix> m_matrix;
};
}
