#include <app/folder_dialog.h>

#include <thread>
#include <utility>
#include <core/file_system.h>
#include <app/resources.h>
#include <system/android_calls.h>

namespace desktop
{
namespace
{
void ask(const char * method, const std::filesystem::path & start, std::shared_ptr<std::atomic<bool>> is_open, PathAnswer answer)
{
    if (is_open->exchange(true))
        return;
    std::thread([method, start = core::toUtf8(start), is_open = std::move(is_open), answer = std::move(answer)] {
        const std::optional<std::string> path = system::android::askText(method, {start});
        is_open->store(false);
        if (path && path->empty())
            answer(std::unexpected(model::Error{model::ErrorCode::Unsupported, "the chosen place has no path"}));
        else
            answer(path.transform([](const std::string & text) { return fromUtf8(text); }));
    }).detach();
}
}

void chooseFolder(SDL_Window *, const std::filesystem::path & start, std::shared_ptr<std::atomic<bool>> is_open, PathAnswer answer)
{
    ask("chooseFolder", start, std::move(is_open), std::move(answer));
}

void chooseSource(SDL_Window *, const std::filesystem::path & start, std::shared_ptr<std::atomic<bool>> is_open, PathAnswer answer)
{
    ask("chooseSource", start, std::move(is_open), std::move(answer));
}

void chooseFile(SDL_Window *, const std::filesystem::path & start, std::shared_ptr<std::atomic<bool>> is_open, FileTypes, PathAnswer answer)
{
    ask("chooseFile", start, std::move(is_open), std::move(answer));
}
}
