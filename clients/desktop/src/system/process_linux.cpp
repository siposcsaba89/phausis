#include <system/system.h>

#include <fstream>
#include <iterator>
#include <string>
#include <time.h>
#include <unistd.h>
#include <SDL3/SDL_power.h>

namespace desktop::system
{
double millisecondsSinceStart()
{
    std::ifstream file("/proc/self/stat");
    std::string text((std::istreambuf_iterator<char>(file)), {});
    text.erase(0, text.rfind(')') + 2);
    for (int field = 3; field < 22; ++field)
        text.erase(0, text.find(' ') + 1);
    timespec now{};
    clock_gettime(CLOCK_BOOTTIME, &now);
    return double(now.tv_sec) * 1e3 + double(now.tv_nsec) * 1e-6 -
        double(std::stoull(text)) * 1e3 / double(sysconf(_SC_CLK_TCK));
}

size_t privateMemory()
{
    std::ifstream file("/proc/self/statm");
    size_t all = 0;
    size_t resident = 0;
    size_t shared = 0;
    file >> all >> resident >> shared;
    return (resident - shared) * size_t(sysconf(_SC_PAGESIZE));
}

size_t freeMemory()
{
    std::ifstream file("/proc/meminfo");
    const std::string name = "MemAvailable:";
    for (std::string line; std::getline(file, line);)
        if (line.starts_with(name))
            return size_t(std::stoull(line.substr(name.size()))) * 1024;
    return 0;
}

bool hasSpareMemory()
{
    constexpr size_t NEEDED = size_t(1) << 30;
    return freeMemory() >= NEEDED;
}

bool hasSparePower()
{
    const SDL_PowerState state = SDL_GetPowerInfo(nullptr, nullptr);
    return state == SDL_POWERSTATE_NO_BATTERY || state == SDL_POWERSTATE_CHARGING || state == SDL_POWERSTATE_CHARGED;
}
}
