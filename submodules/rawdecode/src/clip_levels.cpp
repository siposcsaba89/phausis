#include <clip_levels.h>

#include <algorithm>

namespace rawdecode
{

namespace
{
/// Measured for PixelLight from the brightest samples of raw files. The white level of the file tells the kind of raw file.
struct ClipLevel
{
    std::string_view model;
    float white; /// of the file
    float clipped; /// of the colour that clips first
};

/// Only cameras that a file proves to clip more than 0.5 % below its white level. Each was seen at one ISO.
const ClipLevel MEASURED[] = {
    {"Canon EOS 30D", 4095, 3398},     // ISO 100
    {"Canon EOS 50D", 14512, 13141},   // ISO 100
    {"Canon EOS M3", 16383, 14219},    // ISO 5000
    {"NIKON D1H", 4095, 3961},         // ISO 200
    {"NIKON D40", 4095, 3981},         // ISO 200
    {"NIKON D200", 4028, 3981},        // ISO 100
    {"NIKON D700", 16383, 15556},      // ISO 100
    {"X70", 16383, 15725},             // ISO 6400
    {"DMC-GM1S", 4095, 3311},          // ISO 100
    {"E-M5", 4095, 3791},              // ISO 200
};
}

float clippedWhite(std::string_view model, float white)
{
    const auto known = std::ranges::find_if(MEASURED, [&](const ClipLevel & level) { return level.model == model && level.white == white; });
    return known == std::end(MEASURED) ? white : known->clipped;
}

}
