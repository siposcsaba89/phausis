#pragma once

#include <string>

namespace desktop
{
/// Of the raw files that can be opened, such as "CR2, CR3, NEF". Without DNG, which the texts name themselves.
std::string rawFormatNames();
/// Of all files that can be opened, such as "cr2;cr3;dng;jpg", for a file dialog.
std::string openedExtensions();
}
