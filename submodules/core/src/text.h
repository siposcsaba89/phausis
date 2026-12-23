#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace core
{
bool isUtf8(std::string_view text);
/// For text from files and clients: valid UTF-8 without control characters and at most this many characters.
std::string safeText(std::string_view text, size_t max_characters);
/// The double with the fewest digits that converts back to the same float: 0.7 instead of 0.699999988.
double shortDouble(float value);
}
