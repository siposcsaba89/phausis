#include "pixel_light.h"
#include <thread>
#include <imgui.h>
#include <imgui_impl_glfw_gl3.h>
#include <GLFW/glfw3.h>
#include <vector>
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
        auto  img = m_ctx->createImg(napalm::ImgFormat(napalm::IMG_CHANNEL_FORMAT_INTENSITY,
            napalm::DATA_TYPE_UNORM_INT8),
            napalm::ImgRegion(600, 400), napalm::MEM_FLAG_READ_WRITE | napalm::MEM_FLAG_CREATE_GL_SHARED);
        std::vector<uint8_t> data(600 * 400 * 1, 24);
        img->mapGLImage(0);
        img->write(data.data());
        img->unmapGLImage();
        while (m_window->beginRender() && !se)
        {

            ImGui::Begin("stat");
            ImGui::Text("Application average %.3f ms/frame (%.1f FPS)", 1000.0f / ImGui::GetIO().Framerate, ImGui::GetIO().Framerate);
            ImGui::End();
            ImGui::Begin("test_img");
            auto tex_id = img->getGLTextureID();
            ImGui::Image((ImTextureID)(uint64_t)tex_id, ImVec2(600, 400));
            ImGui::End();

            m_window->render();
            if (ImGui::IsKeyPressed(GLFW_KEY_ESCAPE))
                se = true;

            //std::this_thread::sleep_for(std::chrono::milliseconds(30));
        }
        delete img;
    }
}



int main(int argc, const char * argv[])
{
    pl::PixelLight pl(argc, argv);
    pl.run();
}