#pragma once

#include <filesystem>
#include <string>
#include <dev/report.h>
#include <dev/script.h>

namespace desktop::dev
{
/// The gallery, the large view and two photos of the layout for fingers. It needs a folder with some days, a burst and a subfolder.
void tourGallery(Application & application, Script & script, Report & report, const std::filesystem::path & folder,
    const std::string & direction, float dp);
}
