#include "common/computer.h"

#include <cstdint>
#include <format>
#include <thread>
#include <Windows.h>
#include "wide_text.h"

namespace common
{
namespace
{
constexpr const wchar_t * WINDOWS = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
constexpr const wchar_t * PROCESSOR = L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0";
constexpr int FIRST_BUILD_OF_11 = 22000;

std::string textOf(const wchar_t * key, const wchar_t * name)
{
    wchar_t text[256]{};
    DWORD size = sizeof(text);
    RegGetValueW(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ, nullptr, text, &size);
    std::string result = toUtf8(text);
    result.resize(result.find_last_not_of(' ') + 1);
    return result;
}

std::string describeWindows()
{
    DWORD update = 0, size = sizeof(update);
    RegGetValueW(HKEY_LOCAL_MACHINE, WINDOWS, L"UBR", RRF_RT_REG_DWORD, nullptr, &update, &size);
    const std::string build = textOf(WINDOWS, L"CurrentBuildNumber");
    return std::format("Windows: {} {} {}, build {}.{}", std::atoi(build.c_str()) >= FIRST_BUILD_OF_11 ? 11 : 10,
        textOf(WINDOWS, L"EditionID"), textOf(WINDOWS, L"DisplayVersion"), build, update);
}

std::string describeMemory()
{
    MEMORYSTATUSEX memory{.dwLength = sizeof(memory)};
    GlobalMemoryStatusEx(&memory);
    return std::format("Memory: {:.1f} GB, {:.1f} GB free", double(memory.ullTotalPhys) / (1 << 30), double(memory.ullAvailPhys) / (1 << 30));
}

std::string describeLanguage()
{
    wchar_t region[LOCALE_NAME_MAX_LENGTH]{}, language[LOCALE_NAME_MAX_LENGTH]{};
    GetUserDefaultLocaleName(region, LOCALE_NAME_MAX_LENGTH);
    LCIDToLocaleName(GetUserDefaultUILanguage(), language, LOCALE_NAME_MAX_LENGTH, 0);
    return std::format("Language of Windows: {}, region {}", toUtf8(language), toUtf8(region));
}

std::string describePower()
{
    constexpr BYTE NO_BATTERY = 128, UNKNOWN = 255;
    SYSTEM_POWER_STATUS power{};
    GetSystemPowerStatus(&power);
    const std::string source = power.ACLineStatus == 1 ? "mains" : power.ACLineStatus == 0 ? "battery" : "unknown";
    return power.BatteryFlag & NO_BATTERY || power.BatteryLifePercent == UNKNOWN ? std::format("Power: {}", source) :
        std::format("Power: {}, battery at {} %{}", source, power.BatteryLifePercent, power.SystemStatusFlag ? ", saver on" : "");
}
}

std::vector<std::string> describeComputer()
{
    return {describeWindows(),
        std::format("Processor: {}, {} threads", textOf(PROCESSOR, L"ProcessorNameString"), std::thread::hardware_concurrency()),
        describeMemory(), describeLanguage(), describePower()};
}
}
