#pragma once

#include "app/application.h"

namespace desktop
{
/// Options for everybody. Returns false for an argument it does not know.
bool readOption(StartOptions & options, std::string_view argument);
/// Shows problems of the start in a message box. Returns the exit code.
int runDesktop(StartOptions options, CreateRenderer create_renderer);
}
