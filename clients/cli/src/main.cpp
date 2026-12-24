#include <exception>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>
#ifdef _WIN32
#define NOMINMAX
#include <Windows.h>
#endif
#include <core/file_system.h>
#include <log/crash.h>
#include <log/log.h>
#include "run.h"

namespace
{
int run(const std::vector<std::filesystem::path> & arguments)
{
    if (const auto written = logging::writeCrashFile())
        return *written;
    try
    {
        std::vector<std::string> words;
        for (const std::filesystem::path & argument : arguments)
            words.push_back(core::toUtf8(argument));
        const int result = cli::run(words);
        logging::finish();
        return result;
    }
    catch (const std::exception & e)
    {
        std::cerr << "Error: " << e.what() << "\n";
        logging::error("{}", e.what());
        logging::finish();
        return 1;
    }
}
}

#ifdef _WIN32
int wmain(int count, wchar_t ** arguments)
{
    SetConsoleOutputCP(CP_UTF8);
    return run({arguments + 1, arguments + count});
}
#else
int main(int count, char ** arguments)
{
    return run({arguments + 1, arguments + count});
}
#endif
