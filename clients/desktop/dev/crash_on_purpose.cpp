#include "dev/crash_on_purpose.h"

#include <cstdlib>
#include <stdexcept>
#include <thread>

namespace desktop::dev
{
namespace
{
int fillStack(int depth)
{
    volatile char data[4096]{};
    data[0] = char(depth);
    return fillStack(depth + 1) + data[0];
}
}

void crashOnPurpose(std::string_view kind)
{
    if (kind == "read")
        static_cast<void>(*static_cast<volatile int *>(nullptr));
    else if (kind == "throw")
        throw std::runtime_error("thrown on purpose");
    else if (kind == "worker")
        std::thread([] { throw std::runtime_error("thrown on purpose by a worker"); }).join();
    else if (kind == "stack")
        fillStack(0);
    else if (kind == "abort")
        std::abort();
    else if (kind == "kill")
        std::_Exit(1);
}
}
