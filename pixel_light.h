#pragma once

//#ifdef WIN32
//#define GLFW_EXPOSE_NATIVE_WIN32
//#define GLFW_EXPOSE_NATIVE_WGL
//#endif

#ifndef WIN32
#define GLFW_EXPOSE_NATIVE_X11
#define GLFW_EXPOSE_NATIVE_GLX
#endif

#include <imgui.h>
#include <imgui_impl_glfw_gl3.h>
#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>
#include <napalm/napalm.h>

int alma()
{
    auto dev_info = napalm::getPlatformAndDeviceInfo("OpenCL");
    for (int32_t i = 0; i < dev_info->num_platforms; ++i)
    {
        std::cout << dev_info->platforms[i] << std::endl;
        for (int32_t j = 0; j < dev_info->num_devices[i]; ++j)
        {
            std::cout << "\t" << dev_info->device_names[i][j] << std::endl;
        }
    }
    delete dev_info;
    return 0;
}