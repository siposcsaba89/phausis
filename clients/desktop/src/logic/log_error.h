#pragma once

#include <string_view>
#include <model/error.h>

namespace desktop
{
/// The technical reason of what the window tells in friendly words, or of what it does not tell.
void logError(std::string_view what, const model::Error & error);
}
