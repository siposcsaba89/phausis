#include <cstdio>
#include <fstream>
#include <iomanip>
#include <stdexcept>
#include <CVLight/camera_look.h>
#include <CVLight/cv_light.h>

namespace code = cvl;
#include "before_move_cases.h"

namespace
{
napalm::Context & unusedContext()
{
    alignas(16) static char storage[1024];
    return reinterpret_cast<napalm::Context &>(storage);
}

template <typename T>
std::string json(const std::vector<T> & values)
{
    std::ostringstream out;
    out << std::setprecision(9) << "[";
    for (size_t i = 0; i < values.size(); ++i)
        out << (i ? "," : "") << values[i];
    out << "]";
    return out.str();
}
}

namespace before_move
{
void update(cvl::UserCameraProfile & user, const cvl::CameraProfile & profile)
{
    user.updateCameraProfile(profile, unusedContext());
}

void update(cvl::UserCameraProfile & user, const cvl::CameraProfile & profile, const Eigen::Vector2f & xy_white)
{
    user.updateCameraProfile(profile, unusedContext(), xy_white);
}

void update(cvl::UserCameraProfile & user, const cvl::CameraProfile & profile, const Eigen::Vector3f & neutral)
{
    user.updateCameraProfile(profile, unusedContext(), neutral);
}

cvl::CameraProfile lookProfile(const LookInput & input, const cvl::CameraProfile & base)
{
    const std::string file = "before_move_look.json";
    std::ofstream(file) << "{\"cameras\":[\"camera\"],\"quality\":\"good\",\"matrix_cam_wb_to_srgb\":" << json(input.matrix)
        << ",\"tone_curve\":{\"x\":" << json(input.curve_x) << ",\"y\":" << json(input.curve_y)
        << "},\"colour_stage\":{\"luma_weights\":" << json(input.luma_weights)
        << ",\"chroma_matrix_cb_cr\":" << json(input.chroma_matrix)
        << ",\"saturation\":{\"luma\":" << json(input.saturation_luma) << ",\"gain\":" << json(input.saturation_gain)
        << "}},\"hue_sat_map\":{\"dims\":" << json(input.map_size) << ",\"data\":" << json(input.map_values) << "}}";
    cvl::CameraProfile profile;
    const bool loaded = cvl::loadCameraLook(file, "camera", base, profile);
    std::remove(file.c_str());
    if (!loaded)
        throw std::runtime_error("cannot load the look");
    return profile;
}
}

int main(int argc, char ** argv)
{
    if (argc != 2)
        return 1;
    std::ofstream out(argv[1], std::ios::binary);
    out << "#pragma once\n\n#include <string>\n#include <utility>\n#include <vector>\n\n"
           "inline const std::vector<std::pair<std::string, std::vector<float>>> BEFORE_MOVE_VALUES = {\n";
    for (const auto & [name, values] : before_move::allCases())
    {
        out << "{\"" << name << "\", {";
        for (size_t i = 0; i < values.size(); ++i)
        {
            char text[40];
            std::snprintf(text, sizeof(text), "%.8ef", values[i]);
            out << (i % 8 ? " " : "\n") << text << ",";
        }
        out << "}},\n";
    }
    out << "};\n";
    return out.good() ? 0 : 1;
}
