#pragma once

#include <filesystem>
#include <string>

namespace common
{
std::filesystem::path logFolder();
/// The log of this program, window, cli or mcp, with the version and the data of the computer.
void startLog(const std::string & program, bool also_to_stderr = false);
}
