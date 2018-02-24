#include "pixel_light.h"
#include <thread>
#include <imgui.h>
#include <imgui_impl_glfw_gl3.h>
#include <GLFW/glfw3.h>

namespace pl
{
    PixelLight::PixelLight(int argc, const char * argv[])
    {
        m_window.reset(new Window(1600, 900));
        napalm::GLSharedInfo window_data;
        m_window->getWindowData(window_data);
        
        m_ctx = napalm::createContext("OpenCL", 1, 0, 5, &window_data);

    }

    PixelLight::~PixelLight()
    {
        napalm::destroyContext(m_ctx);
        m_window.reset();
    }
    void PixelLight::run()
    {
        bool se = false;
        while (m_window->beginRender() && !se)
        {

            ImGui::Begin("stat");
            ImGui::Text("Application average %.3f ms/frame (%.1f FPS)", 1000.0f / ImGui::GetIO().Framerate, ImGui::GetIO().Framerate);
            ImGui::End();
            m_window->render();
            if (ImGui::IsKeyPressed(GLFW_KEY_ESCAPE))
                se = true;

            //std::this_thread::sleep_for(std::chrono::milliseconds(30));
        }
    }
}



int main(int argc, const char * argv[])
{
    pl::PixelLight pl(argc, argv);
    pl.run();
}