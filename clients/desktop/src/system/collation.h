#pragma once

#include <string>
#include <string_view>

namespace desktop::system
{
/// Texts have the order of these keys, compared byte by byte, in the lists of the system. Capital letters do not matter.
std::string collationKey(std::string_view text);
}
