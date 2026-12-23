#include "system/file_browser.h"

#include <SDL3/SDL_misc.h>
#include <core/file_system.h>

namespace desktop::system
{
void showFile(const std::filesystem::path & file)
{
    showFolder(file.parent_path());
}

void showFolder(const std::filesystem::path & folder)
{
    SDL_OpenURL(("file://" + core::toUtf8(folder)).c_str());
}
}
