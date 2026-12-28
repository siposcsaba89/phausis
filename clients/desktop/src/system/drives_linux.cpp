#include <system/folders.h>

#include <cstdlib>

namespace desktop::system
{
std::vector<Drive> drives()
{
    std::vector<Drive> drives;
    if (const char * home = std::getenv("HOME"))
        drives.push_back({home, "Home"});
    drives.push_back({"/", "/"});
    return drives;
}

std::optional<std::string> driveLabel(const Drive & drive)
{
    return drive.label;
}
}
