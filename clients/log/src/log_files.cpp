#include "log/log_files.h"

#include <algorithm>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>
#include <string>
#include <system_error>
#include "append.h"
#ifdef _WIN32
#include <Windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace logging
{
namespace
{
constexpr std::string_view OLDER_HALF = ".1";
constexpr std::streamoff TAIL = 4096;

/// Date, time, program and process, without what follows them.
std::string stemOf(const fs::path & file)
{
    std::string stem = file.stem().string();
    if (stem.ends_with(OLDER_HALF))
        stem.resize(stem.size() - OLDER_HALF.size());
    return stem;
}

std::string_view programOf(std::string_view stem)
{
    const size_t end = stem.rfind('_');
    const size_t start = end == stem.npos || end == 0 ? stem.npos : stem.rfind('_', end - 1);
    return start == stem.npos ? std::string_view() : stem.substr(start + 1, end - start - 1);
}

bool isInUse(const fs::path & log)
{
#ifdef _WIN32
    const HANDLE file = CreateFileW(log.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return true;
    CloseHandle(file);
    return false;
#else
    const int file = ::open(log.c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0)
        return true;
    const bool is_locked = ::flock(file, LOCK_EX | LOCK_NB) != 0;
    ::close(file);
    return is_locked;
#endif
}

std::string lastLineOf(const fs::path & log)
{
    std::ifstream stream(log, std::ios::binary | std::ios::ate);
    stream.seekg(std::max<std::streamoff>(0, std::streamoff(stream.tellg()) - TAIL));
    std::string text(std::istreambuf_iterator<char>(stream), {});
    text.resize(text.find_last_not_of("\r\n") + 1);
    return text.substr(text.rfind('\n') + 1);
}
}

std::vector<fs::path> filesIn(const fs::path & folder, std::string_view ending, std::string_view program)
{
    std::vector<fs::path> files;
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error))
        if (const fs::path file = it->path(); file.extension() == fs::path(ending))
            if (const std::string found(programOf(stemOf(file))); !found.empty() && (program.empty() || found == program))
                files.push_back(file);
    std::ranges::sort(files, std::greater());
    return files;
}

void keepNewest(const fs::path & folder, std::string_view ending, std::string_view program, size_t count)
{
    std::set<std::string> kept;
    for (const fs::path & file : filesIn(folder, ending, program))
    {
        const std::string stem = stemOf(file);
        if (kept.contains(stem) || kept.size() < count)
        {
            kept.insert(stem);
            continue;
        }
        std::error_code in_use;
        fs::remove(file, in_use);
    }
}

std::vector<fs::path> takeUnexpectedEnds(const fs::path & folder)
{
    std::vector<fs::path> ends;
    for (const fs::path & log : filesIn(folder, LOG_ENDING))
    {
        std::error_code ignored;
        const std::string stem = stemOf(log);
        if (log.stem().string() != stem ||
            (programOf(stem) != WINDOW && !fs::exists(fs::path(log).replace_extension(CRASH_ENDING), ignored)) || isInUse(log))
            continue;
        if (const std::string line = lastLineOf(log); line.ends_with(END) || line.ends_with(TOLD))
            continue;
        appendTo(log, Level::Info, TOLD);
        ends.push_back(log);
    }
    return ends;
}
}
