#include "app/start.h"

#include <format>
#include <log/log.h>
#include <logic/layout.h>
#include <model/program_name.h>
#include "app/resources.h"

namespace desktop
{
std::filesystem::path fullPath(std::string_view argument)
{
    const std::filesystem::path path = fromUtf8(argument);
    std::error_code error;
    std::filesystem::path full = std::filesystem::absolute(path, error);
    return error ? path : full.make_preferred();
}

bool readOption(StartOptions & options, std::string_view argument)
{
    if (argument == "--native-title-bar")
        options.native_title_bar = true;
    else if (argument == "--log-frames")
        options.log_frames = true;
    else if (argument == "--validate")
        options.graphics.validation = true;
    else if (constexpr std::string_view NAME = "--screen-colours="; argument.starts_with(NAME))
        options.screen_choice = findScreenChoice(argument.substr(NAME.size()));
    else if (constexpr std::string_view CHIP = "--graphics-chip="; argument.starts_with(CHIP))
        options.graphics.chip = argument.substr(CHIP.size());
    else if (constexpr std::string_view LAYOUT = "--layout="; argument.starts_with(LAYOUT) &&
             isLayoutChoice(argument.substr(LAYOUT.size())))
        options.layout = argument.substr(LAYOUT.size());
    else if (!argument.starts_with("--"))
        options.path = fullPath(argument);
    else
        return false;
    return true;
}

int runDesktop(StartOptions options, CreateRenderer create_renderer)
{
    const SdlSession sdl;
    const auto fail = [](const std::string & reason) {
        const std::string text = std::format("{} cannot start: {}.", model::PROGRAM_NAME, reason);
        logging::error("{}", text);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, model::PROGRAM_NAME, text.c_str(), nullptr);
        return 1;
    };
    if (!sdl.error().empty())
        return fail(sdl.error());
    const auto application = Application::create(std::move(options), std::move(create_renderer));
    if (!application)
        return fail(application.error().message);
    (*application)->run();
    return 0;
}
}
