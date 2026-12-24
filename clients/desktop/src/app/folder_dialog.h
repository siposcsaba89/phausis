#pragma once

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <model/error.h>

struct SDL_Window;

namespace desktop
{
/// The answer comes from another thread, perhaps after the end of the window, and is empty when the user has chosen nothing.
using PathAnswer = std::function<void(model::Result<std::optional<std::filesystem::path>>)>;

/// Both ask with the dialog of the system, and do nothing while another one is open.
void chooseFolder(SDL_Window * window, const std::filesystem::path & start, std::shared_ptr<std::atomic<bool>> is_open,
    PathAnswer answer);
/// The texts are the name of the photos and of all files in the list of types.
void choosePhoto(SDL_Window * window, const std::filesystem::path & start, std::shared_ptr<std::atomic<bool>> is_open,
    std::string photos, std::string all_files, PathAnswer answer);
}
