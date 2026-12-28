#include <system/folders.h>

#include <system/android_calls.h>

namespace desktop::system
{
std::vector<Drive> drives()
{
    std::vector<Drive> drives;
    const std::vector<std::string> texts = android::askTexts("drives");
    for (size_t i = 0; i + 1 < texts.size(); i += 2)
        drives.push_back({texts[i], texts[i + 1]});
    return drives;
}

std::optional<std::string> driveLabel(const Drive & drive)
{
    return drive.label;
}
}
