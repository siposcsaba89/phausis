#include "wide_text.h"

#include <algorithm>
#include <cwctype>
#ifdef _WIN32
#include <Windows.h>
#else
#include <cwchar>
#include <filesystem>
#include <locale.h>
#include <wctype.h>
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

bool isLetterOrDigit(wchar_t c)
{
    return std::iswalnum(c) != 0;
}
#else
namespace
{
locale_t utf8Locale()
{
    static const locale_t LOCALE = ::newlocale(LC_CTYPE_MASK, "C.UTF-8", nullptr);
    return LOCALE;
}
}

std::wstring toWide(std::string_view utf8)
{
    const locale_t before = ::uselocale(utf8Locale());
    std::wstring text;
    std::mbstate_t state{};
    for (size_t i = 0; i < utf8.size();)
    {
        wchar_t c = L'\0';
        const size_t size = std::mbrtowc(&c, utf8.data() + i, utf8.size() - i, &state);
        const bool is_damaged = size > utf8.size() - i;
        if (is_damaged)
            state = {};
        text += is_damaged ? L'?' : c;
        i += is_damaged || size == 0 ? 1 : size;
    }
    ::uselocale(before);
    return text;
}

std::string toUtf8(const std::wstring & text)
{
    return std::filesystem::path(text).string();
}

std::wstring lowerCase(std::wstring text)
{
    const locale_t locale = utf8Locale();
    if (locale)
        std::ranges::transform(text, text.begin(), [&](wchar_t c) { return wchar_t(::towlower_l(wint_t(c), locale)); });
    return text;
}

bool isLetterOrDigit(wchar_t c)
{
    const locale_t locale = utf8Locale();
    return locale ? ::iswalnum_l(wint_t(c), locale) != 0 : std::iswalnum(wint_t(c)) != 0;
}
#endif
}
