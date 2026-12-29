#include "file_names.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <format>
#include <model/program_name.h>
#include "text.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#else
#include <climits>
#include <clocale>
#include <cwchar>
#include <cwctype>
#include <locale.h>
#endif

namespace fs = std::filesystem;

namespace core
{
namespace
{
const size_t MAX_LENGTH = 255;
constexpr size_t LONGEST_ENDING = model::EDIT_ENDING.size() + std::string_view(".corrupt99").size();

std::unexpected<model::Error> refuse(const std::string & reason)
{
    return std::unexpected(model::Error{model::ErrorCode::InvalidValue, "this name cannot be used: " + reason});
}

bool isReserved(std::string_view name)
{
    std::string start(name.substr(0, name.find('.')));
    start.erase(start.find_last_not_of(' ') + 1);
    std::ranges::transform(start, start.begin(), [](unsigned char c) { return char(std::toupper(c)); });
    for (const std::string_view device : {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$", "CLOCK$"})
        if (start == device)
            return true;
    const std::string_view number = std::string_view(start).substr(std::min<size_t>(3, start.size()));
    const std::array<std::string_view, 13> numbers = {"0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "\u00B9", "\u00B2",
        "\u00B3"};
    return (start.starts_with("COM") || start.starts_with("LPT")) && std::ranges::contains(numbers, number);
}
}

model::Result<fs::path> checkedName(const std::string & name, std::string_view ending)
{
    if (name.empty())
        return refuse("it is empty");
    if (!isUtf8(name))
        return refuse("it is not valid UTF-8");
    if (std::ranges::any_of(name, [](unsigned char c) { return c < 0x20 || c == 0x7F; }))
        return refuse("it has control characters");
    if (name.find_first_of("<>:\"/\\|?*") != name.npos)
        return refuse("the characters < > : \" / \\ | ? * are not allowed");
    if (name.front() == ' ' || name.front() == '.' || name.back() == ' ' || name.back() == '.')
        return refuse("it must not start or end with a space or a dot");
    if (isReserved(name))
        return refuse("the system uses it for a device");
    const std::string whole = name + std::string(ending);
    const fs::path path(std::u8string(whole.begin(), whole.end()));
    if (path.native().size() + LONGEST_ENDING > MAX_LENGTH)
        return refuse("it is too long");
    return path;
}
fs::path::string_type nameKey(const fs::path & name)
{
#ifdef _WIN32
    fs::path::string_type key = name.native();
    if (!key.empty())
        LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_UPPERCASE, name.c_str(), int(key.size()), key.data(), int(key.size()), nullptr,
            nullptr, 0);
#else
    static const locale_t UTF8 = ::newlocale(LC_CTYPE_MASK, "C.UTF-8", nullptr);
    const locale_t before = ::uselocale(UTF8);
    const std::string & text = name.native();
    std::string key;
    std::mbstate_t state{};
    for (size_t i = 0; i < text.size();)
    {
        wchar_t c;
        const size_t size = std::mbrtowc(&c, text.data() + i, text.size() - i, &state);
        if (size == 0 || size > text.size() - i)
        {
            state = {};
            key += text[i++];
            continue;
        }
        char upper[MB_LEN_MAX];
        key.append(upper, std::wcrtomb(upper, wchar_t(std::towupper(wint_t(c))), &state));
        i += size;
    }
    ::uselocale(before);
#endif
    return key;
}
}
