#pragma once

#include <string_view>

namespace rawdecode
{

/// The lowest value at which this camera clips, or the white level of the file when the camera does not clip below it.
float clippedWhite(std::string_view model, float white);

}
