#pragma once

#include <string_view>

namespace model
{
inline constexpr const char * FULL_PROGRAM_NAME = "Phausis RAW";
/// Also of the folders with the data of the user.
inline constexpr const char * PROGRAM_NAME = "Phausis";
/// The edit of IMG_1.CR2 is in IMG_1.CR2.phausis.json.
inline constexpr std::string_view EDIT_ENDING = ".phausis.json";
}
