#include <system/system.h>
#include <system/title_bar.h>

#include <utility>
#include <SDL3/SDL.h>

namespace desktop::system
{
std::vector<const char *> surfaceExtensions(SDL_Window *)
{
    return {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME};
}

VkResult createSurface(VkInstance instance, SDL_Window * window, VkSurfaceKHR & surface)
{
    auto * const native = static_cast<ANativeWindow *>(
        SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER, nullptr));
    if (!native)
        return VK_ERROR_SURFACE_LOST_KHR;
    const VkAndroidSurfaceCreateInfoKHR info{.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR, .window = native};
    const auto create = reinterpret_cast<PFN_vkCreateAndroidSurfaceKHR>(vkGetInstanceProcAddr(instance, "vkCreateAndroidSurfaceKHR"));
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

void onEndOfSession(SDL_Window *, void (*)())
{
}

bool hasSlowGraphics()
{
    return true;
}

void useParentConsole()
{
}

TitleBar::~TitleBar() = default;

bool TitleBar::install(SDL_Window *, std::function<Area(int x, int y)>, std::function<void()>)
{
    return false;
}

void TitleBar::remove()
{
}

bool TitleBar::isHovered() const
{
    return false;
}

bool TitleBar::isMaximiseHovered() const
{
    return false;
}

bool TitleBar::isMaximisePressed() const
{
    return false;
}

void TitleBar::savePlacement()
{
}

void TitleBar::restorePlacement()
{
}
}
