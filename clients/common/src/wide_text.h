#pragma once

#include <string>
#include <string_view>

namespace common
{
/// Damaged parts of the text become question marks.
std::wstring toWide(std::string_view utf8);
std::string toUtf8(const std::wstring & text);
/// Has the same length, so places in the text stay the same.
std::wstring lowerCase(std::wstring text);
bool isLetterOrDigit(wchar_t c);
}
