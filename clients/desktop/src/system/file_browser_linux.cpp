#include "system/file_browser.h"

#include <format>
#include <string>
#include <string_view>
#include <SDL3/SDL_misc.h>
#include <SDL3/SDL_process.h>

namespace desktop::system
{
namespace
{
std::string addressOf(const std::filesystem::path & path)
{
    const std::string_view plain = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~/";
    std::string address = "file://";
    for (const char c : path.native())
        address += plain.contains(c) ? std::string(1, c) : std::format("%{:02X}", static_cast<unsigned char>(c));
    return address;
}

bool selectInFileManager(const std::filesystem::path & file)
{
    const std::string files = "array:string:" + addressOf(file);
    const char * const command[] = {"dbus-send", "--session", "--print-reply", "--dest=org.freedesktop.FileManager1",
        "/org/freedesktop/FileManager1", "org.freedesktop.FileManager1.ShowItems", files.c_str(), "string:", nullptr};
    SDL_Process * const process = SDL_CreateProcess(command, false);
    int code = -1;
    const bool ended = process && SDL_WaitProcess(process, true, &code);
    SDL_DestroyProcess(process);
    return ended && code == 0;
}
}

bool hasFileBrowser()
{
    return true;
}

void showFile(const std::filesystem::path & file)
{
    if (!selectInFileManager(file))
        showFolder(file.parent_path());
}

void showFolder(const std::filesystem::path & folder)
{
    SDL_OpenURL(addressOf(folder).c_str());
}
}
