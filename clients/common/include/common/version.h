#pragma once

#include <string_view>

namespace common
{
/// Such as 1.0.0-beta.3, for file names and other programs.
std::string_view version();

/// What people see. A daily build adds its commit, such as 0.0.0-dev (1857360), and "changed" when tracked files were.
std::string_view buildVersion();
}
