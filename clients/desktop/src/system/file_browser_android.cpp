#include <system/file_browser.h>

namespace desktop::system
{
bool hasFileBrowser()
{
    return false;
}

void showFile(const std::filesystem::path &)
{
}

void showFolder(const std::filesystem::path &)
{
}
}
