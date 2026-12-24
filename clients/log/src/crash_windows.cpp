#include "log/crash.h"

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cwchar>
#include <exception>
#include <filesystem>
#include <format>
#include <intrin.h>
#include <string>
#include <Windows.h>
#include <dbghelp.h>
#include <shellapi.h>
#include "append.h"
#include "catch_crashes.h"
#include "crash_text_windows.h"
#include "log/log_files.h"

namespace fs = std::filesystem;

namespace logging
{
namespace
{
constexpr const wchar_t * OPTION = L"--write-crash-file";
constexpr DWORD LONGEST_WAIT = 20000;

struct CrashedThread
{
    volatile LONG id = 0;
    EXCEPTION_POINTERS * pointers = nullptr;
};

using WriteDump = decltype(&MiniDumpWriteDump);

/// All that a crash needs is made before, because then hardly anything can be relied on.
struct Prepared
{
    std::wstring program;
    std::wstring command;
    std::wstring crash_file;
    WriteDump write = nullptr;
    CrashedThread thread;
};
Prepared * prepared = nullptr;

WriteDump findWriteDump()
{
    const HMODULE library = LoadLibraryExW(L"dbgcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    return library ? reinterpret_cast<WriteDump>(reinterpret_cast<void *>(GetProcAddress(library, "MiniDumpWriteDump"))) : nullptr;
}

bool writeDump(WriteDump write, HANDLE process, DWORD process_id, const CrashedThread & thread, bool is_other_process, const wchar_t * name)
{
    const HANDLE file = CreateFileW(name, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (!write || file == INVALID_HANDLE_VALUE)
        return false;
    MINIDUMP_EXCEPTION_INFORMATION exception{DWORD(thread.id), thread.pointers, is_other_process};
    const auto type = MINIDUMP_TYPE(MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules | MiniDumpFilterModulePaths |
        MiniDumpIgnoreInaccessibleMemory);
    const bool is_written = write(process, process_id, file, type, &exception, nullptr, nullptr);
    CloseHandle(file);
    return is_written;
}

DWORD WINAPI writeFiles(void *)
{
    STARTUPINFOW startup{.cb = sizeof(startup), .dwFlags = STARTF_FORCEOFFFEEDBACK};
    PROCESS_INFORMATION writer{};
    DWORD code = 1;
    if (CreateProcessW(prepared->program.c_str(), prepared->command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
            nullptr, &startup, &writer) &&
        WaitForSingleObject(writer.hProcess, LONGEST_WAIT) == WAIT_OBJECT_0 && GetExitCodeProcess(writer.hProcess, &code) && code == 0)
        return 0;
    writeDump(prepared->write, GetCurrentProcess(), GetCurrentProcessId(), prepared->thread, false, prepared->crash_file.c_str());
    return 0;
}

LONG WINAPI onCrash(EXCEPTION_POINTERS * pointers)
{
    const LONG id = LONG(GetCurrentThreadId());
    const DWORD code = pointers->ExceptionRecord->ExceptionCode;
    const LONG first = InterlockedCompareExchange(&prepared->thread.id, id, 0);
    if (first == id)
        TerminateProcess(GetCurrentProcess(), code);
    if (first != 0)
        Sleep(INFINITE);
    prepared->thread.pointers = pointers;
    if (code == EXCEPTION_STACK_OVERFLOW)
    {
        if (const HANDLE thread = CreateThread(nullptr, 0, writeFiles, nullptr, 0, nullptr))
            WaitForSingleObject(thread, 2 * LONGEST_WAIT);
    }
    else
        writeFiles(nullptr);
    TerminateProcess(GetCurrentProcess(), code);
    return EXCEPTION_EXECUTE_HANDLER;
}

[[noreturn]] void crash(DWORD code)
{
    CONTEXT context{};
    RtlCaptureContext(&context);
    EXCEPTION_RECORD record{.ExceptionCode = code, .ExceptionFlags = EXCEPTION_NONCONTINUABLE, .ExceptionAddress = _ReturnAddress()};
    EXCEPTION_POINTERS pointers{&record, &context};
    onCrash(&pointers);
    std::_Exit(int(code));
}

[[noreturn]] void giveUp()
{
    try
    {
        if (const std::exception_ptr thrown = std::current_exception())
            std::rethrow_exception(thrown);
    }
    catch (const std::exception & thrown)
    {
        error("Unhandled exception: {}", thrown.what());
    }
    catch (...)
    {
    }
    crash(GAVE_UP);
}
}

void catchCrashes(const fs::path & log)
{
    std::wstring program(32768, L'\0');
    program.resize(GetModuleFileNameW(nullptr, program.data(), DWORD(program.size())));
    prepared = new Prepared{.program = std::move(program), .crash_file = fs::path(log).replace_extension(CRASH_ENDING).native(),
        .write = findWriteDump()};
    prepared->command = std::format(L"\"{}\" {} {} {} \"{}\"", prepared->program, OPTION, GetCurrentProcessId(),
        reinterpret_cast<uintptr_t>(&prepared->thread), log.native());
    SetUnhandledExceptionFilter(onCrash);
    std::set_terminate(giveUp);
    std::signal(SIGABRT, [](int) { giveUp(); }); // std::terminate() on other threads ends here
    _set_purecall_handler([] { crash(PURE_CALL); });
    _set_invalid_parameter_handler([](const wchar_t *, const wchar_t *, const wchar_t *, unsigned, uintptr_t) {
        crash(INVALID_PARAMETER);
    });
}

std::optional<int> writeCrashFile()
{
    if (!std::wcsstr(GetCommandLineW(), OPTION))
        return std::nullopt;
    int count = 0;
    wchar_t ** const arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!arguments || count != 5 || std::wstring_view(arguments[1]) != OPTION)
        return std::nullopt;
    const DWORD process_id = std::wcstoul(arguments[2], nullptr, 10);
    const auto place = reinterpret_cast<const void *>(std::wcstoull(arguments[3], nullptr, 10));
    const fs::path log = arguments[4];
    const HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ | PROCESS_DUP_HANDLE, FALSE, process_id);
    CrashedThread thread;
    if (!process || !readFrom(process, place, thread))
        return 1;
    const bool is_written = writeDump(findWriteDump(), process, process_id, thread, true,
        fs::path(log).replace_extension(CRASH_ENDING).c_str());
    EXCEPTION_POINTERS pointers{};
    EXCEPTION_RECORD record{};
    if (readFrom(process, thread.pointers, pointers) && readFrom(process, pointers.ExceptionRecord, record))
        appendTo(log, Level::Error, "The program crashed: " + describeCrash(process, record));
    keepNewest(log.parent_path(), CRASH_ENDING, {}, MOST_CRASHES);
    return is_written ? 0 : 1;
}
}
