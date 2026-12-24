#pragma once

#include <string_view>

namespace desktop::dev
{
/// Ends the program in one of the ways that real errors do: read, throw, worker, stack, abort or kill.
void crashOnPurpose(std::string_view kind);
}
