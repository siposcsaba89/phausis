#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace rawdecode
{

struct CameraMatrix
{
    std::string_view model; /// as in the file
    uint16_t white; /// 0: all bits are used
    std::array<int16_t, 9> xyz_to_camera; /// for daylight (D65), times 10000
};

/// Null when the camera is not in the list.
const CameraMatrix * findCameraMatrix(std::string_view model);

}
