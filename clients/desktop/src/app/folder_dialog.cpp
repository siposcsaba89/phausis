#include "app/folder_dialog.h"

#include <array>
#include <utility>
#include <SDL3/SDL.h>
#include <core/file_system.h>
#include "app/resources.h"
#include "logic/photo_formats.h"

namespace desktop
{
namespace
{
struct Question
{
    std::shared_ptr<std::atomic<bool>> is_open;
    PathAnswer answer;
    std::string start;
    std::string photos = {};
    std::string all_files = {};
    std::string extensions = {};
    std::array<SDL_DialogFileFilter, 2> filters{};

    const char * place() const { return start.empty() ? nullptr : start.c_str(); }
};

void SDLCALL takeAnswer(void * data, const char * const * files, int)
{
    const std::unique_ptr<Question> question(static_cast<Question *>(data));
    question->is_open->store(false);
    if (!files)
        question->answer(std::unexpected(model::Error{model::ErrorCode::IoFailure, SDL_GetError()}));
    else
        question->answer(*files ? std::optional(fromUtf8(*files)) : std::nullopt);
}
}

void chooseFolder(SDL_Window * window, const std::filesystem::path & start, std::shared_ptr<std::atomic<bool>> is_open,
    PathAnswer answer)
{
    if (is_open->exchange(true))
        return;
    auto * const question = new Question{std::move(is_open), std::move(answer), core::toUtf8(start)};
    SDL_ShowOpenFolderDialog(takeAnswer, question, window, question->place(), false);
}

void choosePhoto(SDL_Window * window, const std::filesystem::path & start, std::shared_ptr<std::atomic<bool>> is_open,
    std::string photos, std::string all_files, PathAnswer answer)
{
    if (is_open->exchange(true))
        return;
    auto * const question = new Question{std::move(is_open), std::move(answer), core::toUtf8(start), std::move(photos),
        std::move(all_files), openedExtensions()};
    question->filters = {{{question->photos.c_str(), question->extensions.c_str()}, {question->all_files.c_str(), "*"}}};
    SDL_ShowOpenFileDialog(takeAnswer, question, window, question->filters.data(), int(question->filters.size()),
        question->place(), false);
}
}
