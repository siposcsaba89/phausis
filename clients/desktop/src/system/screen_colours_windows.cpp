#include "system/screen_colours.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string_view>
#include <SDL3/SDL.h>
#include <windows.h>
#include <dxgi1_6.h>
#include <icm.h>
#include <wrl/client.h>
#include <core/file_system.h>

namespace desktop::system
{
namespace
{
using Microsoft::WRL::ComPtr;

HMONITOR monitorOf(SDL_Window * window)
{
    return static_cast<HMONITOR>(SDL_GetPointerProperty(SDL_GetDisplayProperties(SDL_GetDisplayForWindow(window)),
        SDL_PROP_DISPLAY_WINDOWS_HMONITOR_POINTER, nullptr));
}

std::vector<DISPLAYCONFIG_PATH_INFO> activePaths()
{
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    LONG result = ERROR_INSUFFICIENT_BUFFER;
    while (result == ERROR_INSUFFICIENT_BUFFER) // a screen can come between the calls
    {
        UINT32 path_count = 0, mode_count = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count) != ERROR_SUCCESS)
            return {};
        paths.resize(path_count);
        modes.resize(mode_count);
        result = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &path_count, paths.data(), &mode_count, modes.data(), nullptr);
        paths.resize(path_count);
    }
    return result == ERROR_SUCCESS ? paths : std::vector<DISPLAYCONFIG_PATH_INFO>();
}

template <typename Info>
bool ask(Info & info, DISPLAYCONFIG_DEVICE_INFO_TYPE type, LUID adapter, UINT32 id)
{
    info.header = {type, sizeof(info), adapter, id};
    return DisplayConfigGetDeviceInfo(&info.header) == ERROR_SUCCESS;
}

/// HDR, or the automatic colour management without HDR. DXGI knows only the first one. The older question is for Windows
/// before 11 24H2. Empty when it does not answer.
std::optional<bool> isManaged(const DISPLAYCONFIG_PATH_TARGET_INFO & target)
{
    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO_2 now{};
    if (ask(now, DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO_2, target.adapterId, target.id))
        return now.advancedColorActive || now.activeColorMode != DISPLAYCONFIG_ADVANCED_COLOR_MODE_SDR;
    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO before{};
    if (ask(before, DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO, target.adapterId, target.id))
        return before.advancedColorEnabled != 0;
    return std::nullopt;
}

/// False when it is not known whether Windows manages the colours.
bool readState(const wchar_t * device, ScreenColours & colours)
{
    bool is_known = false;
    for (const DISPLAYCONFIG_PATH_INFO & path : activePaths())
    {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
        if (!ask(source, DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, path.sourceInfo.adapterId, path.sourceInfo.id) ||
            std::wstring_view(source.viewGdiDeviceName) != device)
            continue;
        const std::optional<bool> is_managed = isManaged(path.targetInfo);
        if (!is_managed)
            return false;
        is_known = true;
        colours.is_managed |= *is_managed;
        DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
        if (colours.id.empty() && ask(target, DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, path.targetInfo.adapterId, path.targetInfo.id))
            colours.id = core::toUtf8(target.monitorDevicePath);
    }
    return is_known;
}

void readProfile(const wchar_t * device, ScreenColours & colours)
{
    const HDC context = CreateDCW(device, nullptr, nullptr, nullptr);
    if (!context)
        return;
    wchar_t name[MAX_PATH];
    DWORD size = MAX_PATH;
    if (GetICMProfileW(context, &size, name))
    {
        const std::filesystem::path file = name;
        std::ifstream stream(file, std::ios::binary);
        colours.profile.assign(std::istreambuf_iterator<char>(stream), {});
        colours.profile_name = core::toUtf8(file.stem());
    }
    DeleteDC(context);
}

/// Windows takes them from the EDID of the screen.
void readPrimaries(HMONITOR monitor, ScreenColours & colours)
{
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
        return;
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0; SUCCEEDED(factory->EnumAdapters1(i, &adapter)); ++i)
    {
        ComPtr<IDXGIOutput> output;
        for (UINT k = 0; SUCCEEDED(adapter->EnumOutputs(k, &output)); ++k)
        {
            ComPtr<IDXGIOutput6> known;
            DXGI_OUTPUT_DESC1 data;
            if (FAILED(output.As(&known)) || FAILED(known->GetDesc1(&data)) || data.Monitor != monitor)
                continue;
            const auto point = [](const FLOAT (&xy)[2]) { return model::Point{xy[0], xy[1]}; };
            colours.primaries = {point(data.RedPrimary), point(data.GreenPrimary), point(data.BluePrimary), point(data.WhitePoint)};
            return;
        }
    }
}
}

ScreenColours screenColours(SDL_Window * window)
{
    ScreenColours colours;
    const HMONITOR monitor = monitorOf(window);
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!monitor || !GetMonitorInfoW(monitor, &info))
        return colours;
    if (!readState(info.szDevice, colours)) // a second conversion would be worse than none
        return colours;
    readProfile(info.szDevice, colours);
    readPrimaries(monitor, colours);
    return colours;
}
}
