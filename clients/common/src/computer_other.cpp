#include "common/computer.h"

#include <format>
#include <fstream>
#include <string_view>
#include <thread>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

namespace common
{
namespace
{
std::string nameOfSystem()
{
#ifdef __ANDROID__
    char version[PROP_VALUE_MAX]{};
    __system_property_get("ro.build.version.release", version);
    return std::format("Android {}", version);
#else
    constexpr std::string_view START = "PRETTY_NAME=";
    std::ifstream file("/etc/os-release");
    for (std::string line; std::getline(file, line);)
        if (line.starts_with(START))
        {
            std::erase(line, '"');
            return line.substr(START.size());
        }
    return "Linux";
#endif
}
}

std::vector<std::string> describeComputer()
{
    return {"System: " + nameOfSystem(), std::format("Processor: {} threads", std::thread::hardware_concurrency())};
}
}
