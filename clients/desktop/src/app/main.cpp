#include <cstdio>
#include <SDL3/SDL_main.h>
#include <rawio/photo_files.h>
#include <render/gpu_renderer.h>
#include "app/start.h"
#include "system/system.h"

int main(int count, char ** arguments)
{
    desktop::system::useParentConsole();
    desktop::StartOptions options;
    for (int i = 1; i < count; ++i)
        if (!desktop::readOption(options, arguments[i]))
            std::fprintf(stderr, "Unknown option: %s\n", arguments[i]);
    return desktop::runDesktop(std::move(options), {
        .renderer = std::make_shared<render::GpuRenderer>(std::make_shared<rawio::PhotoFiles>())});
}
