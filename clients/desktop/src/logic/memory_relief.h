#pragma once

#include <cstdint>

namespace desktop
{
/// What is given back when the memory gets short. Each step includes the ones before it. The edits and what is on the screen always stay.
enum class MemoryRelief
{
    None,
    Prepared, /// photos and previews that nobody asked for yet
    KeptPictures, /// whole pictures of photos that are not visible
    KeptDetail, /// noise reduction that is kept for the next change
    OtherPhotos /// photos that are still loaded, except the visible one
};

/// The bytes are what the program can still take before the system ends it. A warning of the system asks for everything.
MemoryRelief reliefFor(uint64_t spare, bool is_warned);
}
