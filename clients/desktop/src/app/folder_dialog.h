#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <model/error.h>

struct SDL_Window;

namespace desktop
{
/// Asks for a folder with the dialog of the system. The answer comes from another thread, perhaps after the end of the
/// window, and is empty when the user has chosen nothing. Does nothing while another dialog is open.
void chooseFolder(SDL_Window * window, const std::filesystem::path & start, std::shared_ptr<std::atomic<bool>> is_open,
    std::function<void(model::Result<std::optional<std::filesystem::path>>)> answer);
}
