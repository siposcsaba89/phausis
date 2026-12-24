#pragma once

#include <functional>
#include <optional>
#include <SDL3/SDL_events.h>
#include "app/dialogs.h"
#include "app/part.h"
#include "gpu/graphics.h"
#include "logic/actions.h"
#include "logic/screen_matrix.h"

namespace desktop
{
using ReadScreen = std::function<ScreenColours(SDL_Window *)>;

/// Keeps the colours of the window right for its screen, with the dialog for it. The user's choice is kept for each screen.
class ScreenColourTasks final : public Part
{
public:
    /// A choice counts instead of the one in the settings until the user chooses.
    ScreenColourTasks(const Shared & shared, SDL_Window * window, gpu::Graphics & graphics, std::optional<ScreenChoice> choice,
        ReadScreen read);

    void addActions(Actions & actions) override;
    std::vector<DialogField> settings(const Texts & texts) override;
    /// Looks at the screen again when it can be another one, or can have other colours.
    void handle(const SDL_Event & event) override;
private:
    ScreenChoice choice() const;
    void choose(ScreenChoice choice);
    void apply();
    void ask();
    ScreenSource source() const;
    DialogField choiceField(const Texts & texts);
    DialogContent describe(const Texts & texts);

    const Shared & m_shared;
    SDL_Window * m_window;
    gpu::Graphics & m_graphics;
    Dialogs & m_dialogs;
    std::optional<ScreenChoice> m_choice;
    ReadScreen m_read;
    ScreenColours m_screen;
    std::optional<ScreenMatrix> m_matrix;
};
}
