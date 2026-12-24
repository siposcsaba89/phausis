#include "system/system.h"
#include "system/title_bar.h"

#include <fstream>
#include <string>
#include <time.h>
#include <unistd.h>
#include <SDL3/SDL.h>

namespace desktop::system
{
namespace
{
bool isWayland()
{
    return std::string(SDL_GetCurrentVideoDriver()) == "wayland";
}
}

std::vector<const char *> surfaceExtensions(SDL_Window *)
{
    return {VK_KHR_SURFACE_EXTENSION_NAME,
            isWayland() ? VK_KHR_WAYLAND_SURFACE_EXTENSION_NAME : VK_KHR_XLIB_SURFACE_EXTENSION_NAME};
}

VkResult createSurface(VkInstance instance, SDL_Window * window, VkSurfaceKHR & surface)
{
    const SDL_PropertiesID properties = SDL_GetWindowProperties(window);
    if (isWayland())
    {
        const VkWaylandSurfaceCreateInfoKHR info{.sType = VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR,
            .display = static_cast<wl_display *>(
                SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr)),
            .surface = static_cast<wl_surface *>(
                SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr))};
        const auto create = reinterpret_cast<PFN_vkCreateWaylandSurfaceKHR>(
            vkGetInstanceProcAddr(instance, "vkCreateWaylandSurfaceKHR"));
        return create(instance, &info, nullptr, &surface);
    }
    const VkXlibSurfaceCreateInfoKHR info{.sType = VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR,
        .dpy = static_cast<Display *>(
            SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr)),
        .window = Window(SDL_GetNumberProperty(properties, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0))};
    const auto create = reinterpret_cast<PFN_vkCreateXlibSurfaceKHR>(
        vkGetInstanceProcAddr(instance, "vkCreateXlibSurfaceKHR"));
    return create(instance, &info, nullptr, &surface);
}

void waitForCompositor()
{
}

void useDarkFrame(SDL_Window *)
{
}

std::filesystem::path systemFont(int)
{
    return {};
}

void useParentConsole()
{
}

double millisecondsSinceStart()
{
    std::ifstream file("/proc/self/stat");
    std::string text((std::istreambuf_iterator<char>(file)), {});
    text.erase(0, text.rfind(')') + 2);
    for (int field = 3; field < 22; ++field)
        text.erase(0, text.find(' ') + 1);
    timespec now{};
    clock_gettime(CLOCK_BOOTTIME, &now);
    return double(now.tv_sec) * 1e3 + double(now.tv_nsec) * 1e-6 -
        double(std::stoull(text)) * 1e3 / double(sysconf(_SC_CLK_TCK));
}

size_t privateMemory()
{
    std::ifstream file("/proc/self/statm");
    size_t all = 0;
    size_t resident = 0;
    size_t shared = 0;
    file >> all >> resident >> shared;
    return (resident - shared) * size_t(sysconf(_SC_PAGESIZE));
}

size_t freeMemory()
{
    std::ifstream file("/proc/meminfo");
    const std::string name = "MemAvailable:";
    for (std::string line; std::getline(file, line);)
        if (line.starts_with(name))
            return size_t(std::stoull(line.substr(name.size()))) * 1024;
    return 0;
}

bool hasSparePower()
{
    const SDL_PowerState state = SDL_GetPowerInfo(nullptr, nullptr);
    return state == SDL_POWERSTATE_NO_BATTERY || state == SDL_POWERSTATE_CHARGING || state == SDL_POWERSTATE_CHARGED;
}

TitleBar::~TitleBar() = default;

bool TitleBar::install(SDL_Window *, std::function<Area(int x, int y)>, std::function<void()>)
{
    return false;
}

void TitleBar::remove()
{
}

bool TitleBar::isMaximiseHovered() const
{
    return m_hovered;
}

bool TitleBar::isMaximisePressed() const
{
    return m_pressed;
}

void TitleBar::savePlacement()
{
}

void TitleBar::restorePlacement()
{
}
}
