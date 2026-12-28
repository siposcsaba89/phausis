#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace desktop::system
{
/// The same order from the Java part of Android, whose functions for C++ exist only from API 33. Nothing in a program without Java.
std::optional<std::string> javaCollationKey(std::u16string_view text);
}
