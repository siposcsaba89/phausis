#include "app/folder_dialog.h"

#include <array>
#include <utility>
#include <SDL3/SDL.h>
#include <core/file_system.h>
#include "app/resources.h"

namespace desktop
{
namespace
{
struct Question
{
    std::shared_ptr<std::atomic<bool>> is_open;
    PathAnswer answer;
    std::string start;
    FileTypes types = {};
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

void chooseSource(SDL_Window * window, const std::filesystem::path & start, std::shared_ptr<std::atomic<bool>> is_open,
    PathAnswer answer)
{
    chooseFolder(window, start, std::move(is_open), std::move(answer));
}

void chooseFile(SDL_Window * window, const std::filesystem::path & start, std::shared_ptr<std::atomic<bool>> is_open,
    FileTypes types, PathAnswer answer)
{
    if (is_open->exchange(true))
        return;
    auto * const question = new Question{std::move(is_open), std::move(answer), core::toUtf8(start), std::move(types)};
    question->filters = {{{question->types.name.c_str(), question->types.endings.c_str()}, {question->types.all_files.c_str(), "*"}}};
    SDL_ShowOpenFileDialog(takeAnswer, question, window, question->filters.data(), int(question->filters.size()),
        question->place(), false);
}
}
