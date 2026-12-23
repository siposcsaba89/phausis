#include "text.h"

#include <algorithm>
#include <array>
#include <charconv>

namespace core
{
namespace
{
/// Returns 0 when the text does not start with a valid character.
size_t firstCharacterSize(std::string_view text)
{
    const auto byte = [&](size_t i) { return i < text.size() ? static_cast<unsigned char>(text[i]) : 0u; };
    const auto follows = [&](size_t i) { return (byte(i) & 0xC0u) == 0x80u; };
    const unsigned first = byte(0), second = byte(1);
    if (first < 0x80)
        return text.empty() ? 0 : 1;
    if (first >= 0xC2 && first <= 0xDF)
        return follows(1) ? 2 : 0;
    if (first >= 0xE0 && first <= 0xEF)
    {
        const bool overlong = first == 0xE0 && second < 0xA0;
        const bool surrogate = first == 0xED && second > 0x9F;
        return follows(1) && follows(2) && !overlong && !surrogate ? 3 : 0;
    }
    if (first >= 0xF0 && first <= 0xF4)
    {
        const bool overlong = first == 0xF0 && second < 0x90;
        const bool too_large = first == 0xF4 && second > 0x8F;
        return follows(1) && follows(2) && follows(3) && !overlong && !too_large ? 4 : 0;
    }
    return 0;
}
}

bool isUtf8(std::string_view text)
{
    while (!text.empty())
    {
        const size_t size = firstCharacterSize(text);
        if (size == 0)
            return false;
        text.remove_prefix(size);
    }
    return true;
}

std::string safeText(std::string_view text, size_t max_characters)
{
    std::string result;
    for (size_t count = 0; !text.empty(); ++count)
    {
        if (count == max_characters)
            return result + "\u2026";
        const size_t size = firstCharacterSize(text);
        const unsigned char first = static_cast<unsigned char>(text[0]);
        if (size == 0)
            result += "\uFFFD";
        else if (first < 0x20 || first == 0x7F)
            result += ' ';
        else
            result += text.substr(0, size);
        text.remove_prefix(std::max<size_t>(size, 1));
    }
    return result;
}

double shortDouble(float value)
{
    std::array<char, 64> text;
    const char * end = std::to_chars(text.data(), text.data() + text.size(), value).ptr;
    double result = 0.0;
    std::from_chars(text.data(), end, result);
    return static_cast<float>(result) == value ? result : value;
}
}
