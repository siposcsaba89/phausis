#include "system/file_browser.h"

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>

namespace desktop::system
{
namespace
{
class ComSession
{
public:
    ComSession() : m_started(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)))
    {
    }
    ~ComSession()
    {
        if (m_started)
            CoUninitialize();
    }
    ComSession(const ComSession &) = delete;
    ComSession & operator=(const ComSession &) = delete;
private:
    bool m_started;
};
}

bool hasFileBrowser()
{
    return true;
}

void showFile(const std::filesystem::path & file)
{
    const ComSession com;
    if (PIDLIST_ABSOLUTE item = ILCreateFromPathW(file.c_str()))
    {
        SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
        ILFree(item);
    }
}

void showFolder(const std::filesystem::path & folder)
{
    const ComSession com;
    if (const DWORD attributes = GetFileAttributesW(folder.c_str());
        attributes != INVALID_FILE_ATTRIBUTES && attributes & FILE_ATTRIBUTE_DIRECTORY)
        ShellExecuteW(nullptr, L"explore", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
}
