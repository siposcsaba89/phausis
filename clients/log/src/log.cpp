#include "log/log.h"

#include <cstdio>
#include <ctime>
#include <memory>
#include <mutex>
#define SPDLOG_USE_STD_FORMAT
#define SPDLOG_WCHAR_FILENAMES
#include <spdlog/logger.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_sinks.h>
#include "append.h"
#include "catch_crashes.h"
#include "log/log_files.h"
#ifndef _WIN32
#include <sys/file.h>
#endif

namespace fs = std::filesystem;

namespace logging
{
namespace
{
constexpr size_t HALF_LOG = 1 << 20;
constexpr size_t MOST_LOGS = 10;
constexpr const char * PATTERN = "%Y-%m-%d %H:%M:%S.%e %-7l %v";

struct Log
{
    std::mutex mutex;
    std::shared_ptr<spdlog::logger> logger;
    std::vector<std::string> facts;
};

/// Never destroyed: a detached thread can still write while the program ends.
Log & current()
{
    static Log & log = *new Log;
    return log;
}

std::shared_ptr<spdlog::logger> logger()
{
    const std::lock_guard lock(current().mutex);
    return current().logger;
}

spdlog::level::level_enum levelOf(Level level)
{
    switch (level)
    {
    case Level::Info: break;
    case Level::Warning: return spdlog::level::warn;
    case Level::Error: return spdlog::level::err;
    }
    return spdlog::level::info;
}

std::shared_ptr<spdlog::logger> loggerWith(std::vector<spdlog::sink_ptr> sinks)
{
    auto result = std::make_shared<spdlog::logger>("PixelLight", sinks.begin(), sinks.end());
    result->set_pattern(PATTERN);
    result->flush_on(spdlog::level::info);
    result->set_error_handler([](const std::string &) {});
    return result;
}

std::string utf8(const fs::path & path)
{
    const std::u8string text = path.u8string();
    return {text.begin(), text.end()};
}

void beginFile(const spdlog::filename_t &, std::FILE * file)
{
#ifndef _WIN32
    ::flock(::fileno(file), LOCK_SH); // tells other programs that this log is in use
#endif
    for (const std::string & fact : facts())
        std::fprintf(file, "%s\n", fact.c_str());
}
}

void start(const Options & options)
{
    std::error_code ignored;
    fs::create_directories(options.folder, ignored);
    keepNewest(options.folder, LOG_ENDING, options.program, MOST_LOGS - 1);
    const std::tm now = spdlog::details::os::localtime();
    const fs::path file = options.folder / std::format("{:04}-{:02}-{:02}_{:02}-{:02}-{:02}_{}_{}{}", now.tm_year + 1900,
        now.tm_mon + 1, now.tm_mday, now.tm_hour, now.tm_min, now.tm_sec, options.program, spdlog::details::os::pid(), LOG_ENDING);
    try
    {
        std::vector<spdlog::sink_ptr> sinks;
        if (options.also_to_stderr)
        {
            sinks.push_back(std::make_shared<spdlog::sinks::stderr_sink_mt>());
            sinks.back()->set_level(spdlog::level::warn);
        }
        spdlog::file_event_handlers handlers;
        handlers.after_open = beginFile;
        sinks.push_back(std::make_shared<spdlog::sinks::rotating_file_sink_mt>(file.native(), HALF_LOG, 1, false, handlers));
        const std::lock_guard lock(current().mutex);
        current().logger = loggerWith(std::move(sinks));
    }
    catch (const std::exception &)
    {
        return;
    }
    catchCrashes(file);
}

void finish()
{
    write(Level::Info, END);
    const std::lock_guard lock(current().mutex);
    current().logger.reset();
}

void write(Level level, std::string_view text)
{
    if (const auto log = logger())
        log->log(levelOf(level), spdlog::string_view_t(text));
}

void fact(const std::string & text)
{
    write(Level::Info, text);
    const std::lock_guard lock(current().mutex);
    current().facts.push_back(text);
}

std::vector<std::string> facts()
{
    const std::lock_guard lock(current().mutex);
    return current().facts;
}

std::string quoted(const fs::path & file)
{
    return '"' + utf8(file) + '"';
}

std::string quotedFolder(const fs::path & folder)
{
    return quoted(folder / "");
}

void appendTo(const fs::path & log, Level level, std::string_view text)
{
    try
    {
        loggerWith({std::make_shared<spdlog::sinks::basic_file_sink_st>(log.native())})->log(levelOf(level), spdlog::string_view_t(text));
    }
    catch (const std::exception &)
    {
    }
}
}
