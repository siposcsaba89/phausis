#include "wide_text.h"

#include <algorithm>
#include <cwctype>
#ifdef _WIN32
#include <Windows.h>
#endif

namespace common
{
#ifdef _WIN32
std::wstring toWide(std::string_view utf8)
{
    std::wstring text(size_t(MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), text.data(), int(text.size()));
    return text;
}

std::string toUtf8(const std::wstring & text)
{
    std::string utf8(size_t(WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr)), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), utf8.data(), int(utf8.size()), nullptr, nullptr);
    return utf8;
}

std::wstring lowerCase(std::wstring text)
{
    CharLowerBuffW(text.data(), DWORD(text.size()));
    return text;
}
#else
// One character for each byte, which is enough to compare names.
std::wstring toWide(std::string_view utf8)
{
    std::wstring text;
    for (const char c : utf8)
        text += wchar_t(static_cast<unsigned char>(c));
    return text;
}

std::string toUtf8(const std::wstring & text)
{
    std::string utf8;
    for (const wchar_t c : text)
        utf8 += char(c);
    return utf8;
}

std::wstring lowerCase(std::wstring text)
{
    std::ranges::transform(text, text.begin(), [](wchar_t c) { return c < 128 ? wchar_t(std::towlower(wint_t(c))) : c; });
    return text;
}
#endif
}
