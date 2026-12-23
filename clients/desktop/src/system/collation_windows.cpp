#include "system/collation.h"

#include <windows.h>

namespace desktop::system
{
std::string collationKey(std::string_view text)
{
    if (text.empty())
        return {};
    std::wstring wide(text.size(), L'\0');
    wide.resize(size_t(MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), wide.data(), int(wide.size()))));
    constexpr DWORD FLAGS = LCMAP_SORTKEY | NORM_IGNORECASE | SORT_STRINGSORT;
    const auto map = [&](std::string & key) {
        return LCMapStringEx(LOCALE_NAME_USER_DEFAULT, FLAGS, wide.data(), int(wide.size()),
            reinterpret_cast<wchar_t *>(key.data()), int(key.size()), nullptr, nullptr, 0);
    };
    std::string key;
    const int size = map(key);
    if (size <= 0)
        return std::string(text);
    key.resize(size_t(size));
    map(key);
    return key;
}
}
