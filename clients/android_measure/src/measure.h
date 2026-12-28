#pragma once

#include <functional>
#include <string>

namespace measure
{
/// Several commands are separated by semicolons. Each one is shown before it runs.
void run(const std::string & commands, const std::function<void(const std::string &)> & show);
}
