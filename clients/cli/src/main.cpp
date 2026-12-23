#include <exception>
#include <filesystem>
#include <iostream>
#include <vector>
#ifdef _WIN32
#define NOMINMAX
#include <Windows.h>
#endif
#include "options.h"
#include "render_photo.h"

namespace
{
int run(const std::vector<std::filesystem::path> & arguments, const std::filesystem::path & program)
{
    try
    {
        const auto options = cli::parseOptions(arguments);
        if (!options)
        {
            std::cerr << options.error().message << "\n\n" << cli::usage();
            return 2;
        }
        const auto rendered = cli::renderPhoto(*options, program.parent_path() / "profiles");
        if (!rendered)
        {
            std::cerr << "Error: " << rendered.error().message << "\n";
            return 1;
        }
        return 0;
    }
    catch (const std::exception & e)
    {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }
}
}

#ifdef _WIN32
int wmain(int count, wchar_t ** arguments)
{
    SetConsoleOutputCP(CP_UTF8);
    std::vector<wchar_t> program(32768);
    GetModuleFileNameW(nullptr, program.data(), DWORD(program.size()));
    return run({arguments + 1, arguments + count}, program.data());
}
#else
int main(int count, char ** arguments)
{
    return run({arguments + 1, arguments + count}, std::filesystem::weakly_canonical("/proc/self/exe"));
}
#endif
