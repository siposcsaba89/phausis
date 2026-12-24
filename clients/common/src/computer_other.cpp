#include "common/computer.h"

#include <format>
#include <thread>

namespace common
{
std::vector<std::string> describeComputer()
{
    return {std::format("Processor: {} threads", std::thread::hardware_concurrency())};
}
}
