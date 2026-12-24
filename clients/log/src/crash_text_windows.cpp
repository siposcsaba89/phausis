#include "crash_text_windows.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <format>
#include <psapi.h>

namespace logging
{
namespace
{
constexpr DWORD CPP_EXCEPTION = 0xE06D7363; /// of the Visual C++ runtime

std::string readText(HANDLE process, const char * address)
{
    std::string text;
    for (char c = 0; text.size() < 300 && readFrom(process, address + text.size(), c) && c != 0;)
        text += c;
    return text;
}

/// The type and the text of a thrown std::exception, from the data the runtime keeps for its handlers.
std::string describeThrown(HANDLE process, const EXCEPTION_RECORD & record)
{
    if (record.NumberParameters < 4)
        return {};
    const auto base = reinterpret_cast<const char *>(record.ExceptionInformation[3]);
    const auto object = reinterpret_cast<const char *>(record.ExceptionInformation[1]);
    std::array<int32_t, 4> thrown{}; // its last value is the place of the list of types
    int32_t count = 0;
    if (!readFrom(process, reinterpret_cast<const void *>(record.ExceptionInformation[2]), thrown) ||
        !readFrom(process, base + thrown[3], count))
        return {};
    std::string text;
    for (int32_t i = 0; i < count && i < 8; ++i)
    {
        int32_t place = 0;
        std::array<int32_t, 3> type{}; // properties, the name, and where this base is in the object
        if (!readFrom(process, base + thrown[3] + 4 * (i + 1), place) || !readFrom(process, base + place, type))
            break;
        const std::string name = readText(process, base + type[1] + 2 * sizeof(void *));
        if (i == 0)
            text = name;
        const char * what = nullptr;
        if (name == ".?AVexception@std@@" && readFrom(process, object + type[2] + sizeof(void *), what) && what)
            text += ": " + readText(process, what);
    }
    return text;
}

std::string describeCode(HANDLE process, const EXCEPTION_RECORD & record)
{
    switch (record.ExceptionCode)
    {
    case EXCEPTION_ACCESS_VIOLATION:
        return std::format("access violation, {} {:#x}", record.ExceptionInformation[0] == 0 ? "reading" :
            record.ExceptionInformation[0] == 1 ? "writing" : "running", record.ExceptionInformation[1]);
    case EXCEPTION_STACK_OVERFLOW: return "stack overflow";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "division by zero";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "unknown processor instruction";
    case EXCEPTION_IN_PAGE_ERROR: return "a file in use could not be read";
    case CPP_EXCEPTION: return "unhandled exception " + describeThrown(process, record);
    case GAVE_UP: return "std::terminate() or abort()";
    case PURE_CALL: return "call of a pure virtual function";
    case INVALID_PARAMETER: return "invalid parameter for the C runtime";
    }
    return "exception";
}

std::string describePlace(HANDLE process, const void * address)
{
    std::array<HMODULE, 1024> modules{};
    DWORD size = 0;
    if (!EnumProcessModules(process, modules.data(), sizeof(modules), &size))
        return std::format("{}", address);
    for (size_t i = 0; i < modules.size() && i < size / sizeof(HMODULE); ++i)
    {
        MODULEINFO module{};
        wchar_t name[MAX_PATH]{};
        if (!GetModuleInformation(process, modules[i], &module, sizeof(module)))
            continue;
        const auto offset = static_cast<const char *>(address) - static_cast<const char *>(module.lpBaseOfDll);
        if (offset < 0 || offset >= ptrdiff_t(module.SizeOfImage))
            continue;
        GetModuleBaseNameW(process, modules[i], name, MAX_PATH);
        return std::format("{}+{:#x}", std::filesystem::path(name).string(), offset);
    }
    return std::format("{}", address);
}
}

std::string describeCrash(HANDLE process, const EXCEPTION_RECORD & record)
{
    return std::format("{} (code {:#x}) at {}", describeCode(process, record), record.ExceptionCode,
        describePlace(process, record.ExceptionAddress));
}
}
