#include "system/system.h"
#include "system/title_bar.h"

#include <cstdint>
#include <cstdio>
#include <span>
#include <SDL3/SDL.h>
#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <psapi.h>
#include <shlobj.h>
#include <windowsx.h>

namespace desktop::system
{
namespace
{
constexpr COLORREF FRAME_COLOUR = RGB(0x17, 0x17, 0x19);

HWND nativeWindow(SDL_Window * window)
{
    return static_cast<HWND>(SDL_GetPointerProperty(SDL_GetWindowProperties(window),
        SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
}

int frameThickness(HWND window)
{
    const UINT dpi = GetDpiForWindow(window);
    return GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
}

bool hasCaption(HWND window)
{
    return (GetWindowLongPtrW(window, GWL_STYLE) & WS_CAPTION) == WS_CAPTION;
}

void showSystemMenu(HWND window, int x, int y)
{
    const HMENU menu = GetSystemMenu(window, FALSE);
    const bool maximised = IsZoomed(window);
    const auto enable = [menu](UINT command, bool on) {
        EnableMenuItem(menu, command, MF_BYCOMMAND | (on ? MF_ENABLED : MF_GRAYED));
    };
    enable(SC_RESTORE, maximised);
    enable(SC_MOVE, !maximised);
    enable(SC_SIZE, !maximised);
    enable(SC_MAXIMIZE, !maximised);
    SetMenuDefaultItem(menu, SC_CLOSE, FALSE);
    if (const int command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, 0, window, nullptr))
        PostMessageW(window, WM_SYSCOMMAND, command, 0);
}
}

std::vector<const char *> surfaceExtensions(SDL_Window *)
{
    return {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME};
}

VkResult createSurface(VkInstance instance, SDL_Window * window, VkSurfaceKHR & surface)
{
    const VkWin32SurfaceCreateInfoKHR info{.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR,
        .hinstance = GetModuleHandleW(nullptr),
        .hwnd = nativeWindow(window)};
    const auto create = reinterpret_cast<PFN_vkCreateWin32SurfaceKHR>(
        vkGetInstanceProcAddr(instance, "vkCreateWin32SurfaceKHR"));
    return create(instance, &info, nullptr, &surface);
}

void waitForCompositor()
{
    DwmFlush();
}

void useDarkFrame(SDL_Window * window)
{
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(nativeWindow(window), DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    DwmSetWindowAttribute(nativeWindow(window), DWMWA_CAPTION_COLOR, &FRAME_COLOUR, sizeof(FRAME_COLOUR));
}

std::filesystem::path systemFont(int weight)
{
    PWSTR folder = nullptr;
    const HRESULT result = SHGetKnownFolderPath(FOLDERID_Fonts, 0, nullptr, &folder);
    const std::filesystem::path fonts = SUCCEEDED(result) ? folder : L"";
    CoTaskMemFree(folder);
    return fonts.empty() ? fonts : fonts / (weight >= 600 ? L"seguisb.ttf" : L"segoeui.ttf");
}

void onEndOfSession(SDL_Window * window, void (*function)())
{
    const auto process = [](HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR data) -> LRESULT {
        if (message == WM_ENDSESSION && wparam)
            reinterpret_cast<void (*)()>(data)();
        return DefSubclassProc(window, message, wparam, lparam);
    };
    SetWindowSubclass(nativeWindow(window), process, 2, reinterpret_cast<DWORD_PTR>(function));
}

bool hasSlowGraphics()
{
    return false;
}

void useParentConsole()
{
    const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    if (output && output != INVALID_HANDLE_VALUE)
        return;
    if (!AttachConsole(ATTACH_PARENT_PROCESS))
        return;
    FILE * ignored = nullptr;
    freopen_s(&ignored, "CONOUT$", "w", stdout);
    freopen_s(&ignored, "CONOUT$", "w", stderr);
}

double millisecondsSinceStart()
{
    FILETIME created, exited, kernel, user, now;
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    GetSystemTimePreciseAsFileTime(&now);
    const auto ticks = [](FILETIME t) { return uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime; };
    return double(ticks(now) - ticks(created)) * 1e-4;
}

size_t privateMemory()
{
    PROCESS_MEMORY_COUNTERS_EX counters{};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters),
        sizeof(counters));
    return counters.PrivateUsage;
}

size_t freeMemory()
{
    MEMORYSTATUSEX memory{.dwLength = sizeof(memory)};
    return GlobalMemoryStatusEx(&memory) ? size_t(memory.ullAvailPhys) : 0;
}

bool hasSpareMemory()
{
    constexpr size_t NEEDED = size_t(1) << 30;
    return freeMemory() >= NEEDED;
}

std::optional<uint64_t> spareMemory()
{
    return std::nullopt;
}

bool hasSparePower()
{
    SYSTEM_POWER_STATUS power{};
    return GetSystemPowerStatus(&power) && power.ACLineStatus == 1 && power.SystemStatusFlag == 0;
}

struct TitleBar::Native
{
    static LRESULT CALLBACK process(HWND window, UINT message, WPARAM wparam, LPARAM lparam, UINT_PTR, DWORD_PTR data)
    {
        TitleBar & bar = *reinterpret_cast<TitleBar *>(data);
        if (message == WM_NCDESTROY)
            bar.remove();
        else if (hasCaption(window))
        {
            switch (message)
            {
            case WM_NCCALCSIZE:
            {
                if (!wparam)
                    break;
                RECT & area = reinterpret_cast<NCCALCSIZE_PARAMS *>(lparam)->rgrc[0];
                const LONG top = area.top;
                const LRESULT result = DefSubclassProc(window, message, wparam, lparam);
                area.top = top + (IsZoomed(window) ? frameThickness(window) : 0);
                return result;
            }
            case WM_GETDPISCALEDSIZE: return FALSE; // SDL would add the height of the native title bar
            case WM_NCHITTEST:
            {
                const LRESULT result = DefSubclassProc(window, message, wparam, lparam);
                return result == HTCLIENT ? hitTest(bar, window, lparam) : result;
            }
            case WM_NCMOUSEMOVE:
            {
                const bool over_maximise = wparam == HTMAXBUTTON, over_bar = over_maximise || wparam == HTCAPTION || wparam == HTTOP;
                if (over_bar && !bar.m_over_bar)
                {
                    TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE | TME_NONCLIENT, window, 0};
                    TrackMouseEvent(&track);
                }
                bar.setMouse(over_bar, over_maximise, over_maximise && bar.m_pressed);
                break;
            }
            case WM_NCMOUSELEAVE:
            case WM_MOUSEMOVE:
                bar.setMouse(false, false, false);
                break;
            case WM_NCLBUTTONDOWN:
            case WM_NCLBUTTONDBLCLK:
                if (wparam != HTMAXBUTTON)
                    break;
                bar.setMouse(true, true, true);
                return 0;
            case WM_NCLBUTTONUP:
                if (wparam != HTMAXBUTTON)
                    break;
                if (bar.m_pressed)
                    PostMessageW(window, WM_SYSCOMMAND, IsZoomed(window) ? SC_RESTORE : SC_MAXIMIZE, 0);
                bar.setMouse(false, false, false);
                return 0;
            case WM_NCRBUTTONUP:
                if (wparam != HTCAPTION)
                    break;
                showSystemMenu(window, GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
                return 0;
            }
        }
        return DefSubclassProc(window, message, wparam, lparam);
    }

    static LRESULT hitTest(const TitleBar & bar, HWND window, LPARAM position)
    {
        POINT point{GET_X_LPARAM(position), GET_Y_LPARAM(position)};
        ScreenToClient(window, &point);
        if (!IsZoomed(window) && point.y < frameThickness(window))
            return HTTOP;
        switch (bar.m_area_at(point.x, point.y))
        {
        case Area::Drag: return HTCAPTION;
        case Area::Maximise: return HTMAXBUTTON;
        case Area::Content: break;
        }
        return HTCLIENT;
    }
};

TitleBar::~TitleBar()
{
    remove();
}

bool TitleBar::install(SDL_Window * window, std::function<Area(int x, int y)> area_at,
    std::function<void()> on_change)
{
    const HWND native = nativeWindow(window);
    RECT client{};
    m_area_at = std::move(area_at);
    m_on_change = std::move(on_change);
    if (!native || !GetClientRect(native, &client) ||
        !SetWindowSubclass(native, Native::process, 1, reinterpret_cast<DWORD_PTR>(this)))
        return false;
    m_window = native;
    RECT outer = client;
    AdjustWindowRectExForDpi(&outer, DWORD(GetWindowLongPtrW(native, GWL_STYLE)), FALSE, 0, GetDpiForWindow(native));
    RECT place{};
    GetWindowRect(native, &place);
    // The content stays where it is, now that the title bar above it is gone.
    SetWindowPos(native, nullptr, place.left, place.top - outer.top, outer.right - outer.left, outer.bottom,
        SWP_FRAMECHANGED | SWP_NOZORDER | SWP_NOACTIVATE);
    return true;
}

void TitleBar::remove()
{
    if (m_window)
        RemoveWindowSubclass(static_cast<HWND>(m_window), Native::process, 1);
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
    WINDOWPLACEMENT current{sizeof(current)};
    if (!m_window || !GetWindowPlacement(static_cast<HWND>(m_window), &current))
        return;
    const auto bytes = std::as_bytes(std::span(&current, 1));
    m_placement.assign(bytes.begin(), bytes.end());
}

void TitleBar::restorePlacement()
{
    if (m_window && !m_placement.empty())
        SetWindowPlacement(static_cast<HWND>(m_window),
            reinterpret_cast<const WINDOWPLACEMENT *>(m_placement.data()));
    m_placement.clear();
}

void TitleBar::setMouse(bool over_bar, bool over_maximise, bool pressed)
{
    if (over_bar == m_over_bar && over_maximise == m_over_maximise && pressed == m_pressed)
        return;
    m_over_bar = over_bar;
    m_over_maximise = over_maximise;
    m_pressed = pressed;
    m_on_change();
}
}
