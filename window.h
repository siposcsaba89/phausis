#pragma once




#if HAVE_GLEW
#include <GL/glew.h>
#else
#include <GLES2/gl2.h>
#endif
#include <napalm/napalm.h>

struct GLFWwindow;
namespace pl
{
    class Window
    {
    public:
        Window(int width, int height);
        void swapBuffers();
        bool beginRender();
        void render();
        void getWindowData(napalm::GLSharedInfo & window_data);
        ~Window();
    private:
        GLFWwindow * m_window = nullptr;
        int m_width = -1;
        int m_height = -1;
    };
}
