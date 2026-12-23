#include "app/folder_dialog.h"

#include <utility>
#include <SDL3/SDL.h>
#include <core/file_system.h>
#include "app/resources.h"

namespace desktop
{
void chooseFolder(SDL_Window * window, const std::filesystem::path & start, std::shared_ptr<std::atomic<bool>> is_open,
    std::function<void(model::Result<std::optional<std::filesystem::path>>)> answer)
{
    struct Question
    {
        std::shared_ptr<std::atomic<bool>> is_open;
        std::function<void(model::Result<std::optional<std::filesystem::path>>)> answer;
    };
    if (is_open->exchange(true))
        return;
    const auto answered = [](void * data, const char * const * files, int) {
        const std::unique_ptr<Question> question(static_cast<Question *>(data));
        question->is_open->store(false);
        if (!files)
            question->answer(std::unexpected(model::Error{model::ErrorCode::IoFailure, SDL_GetError()}));
        else
            question->answer(*files ? std::optional(fromUtf8(*files)) : std::nullopt);
    };
    SDL_ShowOpenFolderDialog(answered, new Question{std::move(is_open), std::move(answer)}, window,
        core::toUtf8(start).c_str(), false);
}
}
