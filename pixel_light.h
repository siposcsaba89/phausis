#pragma once
#include "window.h"
#include <memory>
#include <napalm/napalm.h>
namespace pl
{
    class Window;
    class PixelLight
    {
    public:
        PixelLight(int argc, const char * argv[]);
        ~PixelLight();

        void run();
    private:
        std::unique_ptr<Window> m_window;
        napalm::Context * m_ctx = nullptr;
    };
}
