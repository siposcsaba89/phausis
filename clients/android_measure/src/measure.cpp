#include <measure.h>

#include <cstdlib>
#include <exception>
#include <ranges>
#include <stdexcept>
#include <vector>
#ifndef _WIN32
#include <fstream>
#include <sys/resource.h>
#include <unistd.h>
#endif
#include <common/program.h>
#include <files.h>
#ifdef __ANDROID__
#include <picked_trial.h>
#endif
#include <report.h>
#include <run.h>
#include <speed.h>

namespace measure
{
namespace
{
std::vector<std::string> split(const std::string & text, char separator)
{
    std::vector<std::string> parts;
    for (const auto & part : text | std::views::split(separator))
        if (std::string word(part.begin(), part.end()); !word.empty())
            parts.push_back(std::move(word));
    return parts;
}

/// Lets the program reserve only so much more, so that it runs out of memory without taking any from other programs.
void limitMemory([[maybe_unused]] double megabytes)
{
#ifndef _WIN32
    uint64_t pages = 0;
    std::ifstream("/proc/self/statm") >> pages;
    const rlimit limit{pages * uint64_t(::getpagesize()) + uint64_t(megabytes * 1e6), RLIM_INFINITY};
    report("limit: {:.0f} MB more, {}", megabytes, ::setrlimit(RLIMIT_AS, &limit) == 0);
#endif
}

void runOne(const std::vector<std::string> & words)
{
    const std::string & command = words.at(0);
    const auto number = [&](size_t index) { return std::stod(words.at(index)); };
    const auto paths = [&](size_t first) { return Files(words.begin() + std::ptrdiff_t(first), words.end()); };
    if (command == "open")
        open(int(number(1)), paths(2));
    else if (command == "copy")
        copy(int(number(1)), paths(2));
    else if (command == "slider")
        slider(int(number(1)), number(2), number(3), words.at(4));
    else if (command == "steady")
        steady(number(1), number(2), words.at(3));
    else if (command == "hold")
        hold(number(1), paths(2));
    else if (command == "images")
        images();
    else if (command == "limit")
        limitMemory(number(1));
    else if (command == "files")
        files(words.at(1), words.at(2));
    else if (command == "folder")
        folder(int(number(1)), words.at(2));
    else if (command == "watch")
        watch(number(1), words.at(2));
#ifdef __ANDROID__
    else if (command == "picked")
        pickedFiles(words.at(1), words.at(2));
    else if (command == "picked_kill" || command == "picked_kill_in_the_middle")
        pickedKill(words.at(1), int(number(2)), command != "picked_kill");
    else if (command == "picked_after")
        pickedAfterKill(words.at(1));
    else if (command == "picked_import")
        pickedImport(words.at(1), words.at(2));
    else if (command == "picked_import_kill" || command == "picked_import_kill_in_the_middle")
        pickedImport(words.at(1), words.at(2), int(number(3)), command != "picked_import_kill");
    else if (command == "picked_import_other")
        pickedImportOfOther(words.at(1), words.at(2));
    else if (command == "picked_import_after")
        pickedImportAfterKill(words.at(1), words.at(2));
    else if (command == "picked_times")
        pickedTimes(words.at(1), words.at(2));
#endif
    else if (command == "cli")
        report("exit code {}", cli::run({words.begin() + 1, words.end()}));
    else if (command == "system")
    {
        std::string line;
        for (const std::string & word : words | std::views::drop(1))
            line += word + " ";
        report("exit code {}", std::system(line.c_str()));
    }
    else
        throw std::runtime_error("there is no such command");
}
}

void run(const std::string & commands, const std::function<void(const std::string &)> & show)
{
    for (const std::string & command : split(commands, ';'))
    {
        const std::vector<std::string> words = split(command, ' ');
        if (words.empty())
            continue;
        show(command);
        report("> {}", command);
        Stopwatch watch;
        try
        {
            runOne(words);
        }
        catch (const std::exception & error)
        {
            report("failed: {}", error.what());
        }
        report("< {:.1f} s", watch.lap() / 1000);
    }
    report("finished");
    show("finished");
}
}
