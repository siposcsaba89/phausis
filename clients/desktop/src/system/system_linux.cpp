#include "system/system.h"
#include "system/title_bar.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <string>
#include <utility>
#include <time.h>
#include <unistd.h>
#include <SDL3/SDL.h>

namespace desktop::system
{
namespace
{
constexpr float EDGE = 5.0f;
constexpr Uint32 BUTTON_CHECK = 10; /// milliseconds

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

void onEndOfSession(SDL_Window *, void (*)())
{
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

bool hasSpareMemory()
{
    constexpr size_t NEEDED = size_t(1) << 30;
    return freeMemory() >= NEEDED;
}

bool hasSparePower()
{
    const SDL_PowerState state = SDL_GetPowerInfo(nullptr, nullptr);
    return state == SDL_POWERSTATE_NO_BATTERY || state == SDL_POWERSTATE_CHARGING || state == SDL_POWERSTATE_CHARGED;
}

struct TitleBar::Native
{
    struct Click
    {
        Uint64 time = 0; /// nanoseconds
        float x = 0.0f, y = 0.0f; /// on the desktop, because the window can move with the mouse
    };
    static inline std::optional<Click> last_click;

    static double hint(const char * name, double otherwise)
    {
        const char * value = SDL_GetHint(name);
        return value ? std::atof(value) : otherwise;
    }

    static bool isNear(float x, float y)
    {
        const double radius = hint(SDL_HINT_MOUSE_DOUBLE_CLICK_RADIUS, 32.0); // as SDL has it
        return std::hypot(x - last_click->x, y - last_click->y) <= radius;
    }

    /// The window manager moves the window as long as the button is down, and could refuse another size until then.
    static void SDLCALL finishDoubleClick(void * id)
    {
        SDL_Window * const window = SDL_GetWindowFromID(SDL_WindowID(reinterpret_cast<uintptr_t>(id)));
        float x = 0.0f, y = 0.0f;
        const bool is_down = SDL_GetGlobalMouseState(&x, &y) & SDL_BUTTON_LMASK;
        if (!window || !last_click)
            return;
        if (is_down)
        {
            waitForButton(id);
            return;
        }
        if (isNear(x, y))
            SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED ? SDL_RestoreWindow(window) : SDL_MaximizeWindow(window);
        last_click.reset();
    }

    static void waitForButton(void * id)
    {
        SDL_AddTimer(BUTTON_CHECK, [](void * data, SDL_TimerID, Uint32) -> Uint32 {
            SDL_RunOnMainThread(finishDoubleClick, data, false);
            return 0;
        }, id);
    }

    static bool SDLCALL onEvent(void * data, SDL_Event * event)
    {
        const TitleBar & bar = *static_cast<const TitleBar *>(data);
        SDL_Window * const window = static_cast<SDL_Window *>(bar.m_window);
        const SDL_WindowID id = SDL_GetWindowID(window);
        const auto is_on_bar = [&](float x, float y) {
            const SDL_Point point{int(x), int(y)};
            return hitTest(window, &point, data) == SDL_HITTEST_DRAGGABLE;
        };
        if (event->type == SDL_EVENT_MOUSE_BUTTON_DOWN && event->button.windowID == id &&
            event->button.button == SDL_BUTTON_RIGHT && is_on_bar(event->button.x, event->button.y))
            SDL_ShowWindowSystemMenu(window, int(event->button.x), int(event->button.y));
        if (event->type != SDL_EVENT_WINDOW_HIT_TEST || event->window.windowID != id)
            return true;
        float x = 0.0f, y = 0.0f;
        SDL_GetMouseState(&x, &y);
        if (!is_on_bar(x, y))
        {
            last_click.reset();
            return true;
        }
        SDL_GetGlobalMouseState(&x, &y);
        const Uint64 now = SDL_GetTicksNS();
        const double longest = hint(SDL_HINT_MOUSE_DOUBLE_CLICK_TIME, 500.0); // as SDL has it
        const bool is_double = last_click && double(now - last_click->time) <= longest * SDL_NS_PER_MS && isNear(x, y);
        last_click = Click{now, x, y};
        if (is_double)
            waitForButton(reinterpret_cast<void *>(uintptr_t(id)));
        return true;
    }

    static SDL_HitTestResult SDLCALL hitTest(SDL_Window * window, const SDL_Point * point, void * data)
    {
        const TitleBar & bar = *static_cast<const TitleBar *>(data);
        if (!(SDL_GetWindowFlags(window) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN)))
            if (const SDL_HitTestResult edge = edgeAt(window, *point); edge != SDL_HITTEST_NORMAL)
                return edge;
        const float density = SDL_GetWindowPixelDensity(window);
        return bar.m_area_at(int(float(point->x) * density), int(float(point->y) * density)) == Area::Drag ?
            SDL_HITTEST_DRAGGABLE : SDL_HITTEST_NORMAL;
    }

    static SDL_HitTestResult edgeAt(SDL_Window * window, SDL_Point point)
    {
        int width = 0, height = 0;
        SDL_GetWindowSize(window, &width, &height);
        const int edge = int(EDGE * SDL_GetWindowDisplayScale(window) / SDL_GetWindowPixelDensity(window));
        const bool left = point.x < edge, right = point.x >= width - edge;
        if (point.y < edge)
            return left ? SDL_HITTEST_RESIZE_TOPLEFT : right ? SDL_HITTEST_RESIZE_TOPRIGHT : SDL_HITTEST_RESIZE_TOP;
        if (point.y >= height - edge)
            return left ? SDL_HITTEST_RESIZE_BOTTOMLEFT : right ? SDL_HITTEST_RESIZE_BOTTOMRIGHT : SDL_HITTEST_RESIZE_BOTTOM;
        return left ? SDL_HITTEST_RESIZE_LEFT : right ? SDL_HITTEST_RESIZE_RIGHT : SDL_HITTEST_NORMAL;
    }
};

TitleBar::~TitleBar()
{
    remove();
}

bool TitleBar::install(SDL_Window * window, std::function<Area(int x, int y)> area_at, std::function<void()> on_change)
{
    m_area_at = std::move(area_at);
    m_on_change = std::move(on_change);
    if (!SDL_SetWindowHitTest(window, Native::hitTest, this))
        return false;
    m_window = window;
    SDL_AddEventWatch(Native::onEvent, this);
    if (SDL_SetWindowBordered(window, false))
        return true;
    remove();
    return false;
}

void TitleBar::remove()
{
    if (m_window)
    {
        SDL_RemoveEventWatch(Native::onEvent, this);
        SDL_SetWindowHitTest(static_cast<SDL_Window *>(m_window), nullptr, nullptr);
    }
    m_window = nullptr;
}

bool TitleBar::isHovered() const
{
    return m_over_bar;
}

bool TitleBar::isMaximiseHovered() const
{
    return m_over_maximise;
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
