#pragma once

#include <functional>
#include <optional>
#include <string>

namespace desktop
{
/// Replaces each <insert file="parts/notice.rml"/> with that file, also inside inserted files. Empty when one cannot be read.
std::optional<std::string> insertFiles(std::string text,
    const std::function<std::optional<std::string>(const std::string & file)> & read);
}
