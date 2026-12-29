#include "common/problem_report.h"

#include <chrono>
#include <cstdlib>
#include <format>
#include <fstream>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <core/edit_files.h>
#include <core/file_saver.h>
#include <core/file_system.h>
#include <core/local_time.h>
#include <log/log.h>
#include <log/log_files.h>
#include <model/program_name.h>
#include "common/private_names.h"
#include "common/settings.h"
#include "common/start_log.h"
#include "common/version.h"
#include "zip_file.h"
#ifdef _WIN32
#include <Windows.h>
#include <shlobj.h>
#endif

namespace fs = std::filesystem;

namespace common
{
namespace
{
struct Text
{
    std::string name;
    std::string content;
};

void addSettings(PrivateNames & names, const Settings & settings)
{
    for (const auto & folders : {settings.mcp_folders, settings.gallery.favourites, settings.gallery.recent})
        for (const fs::path & folder : folders)
            names.addFolder(folder);
    for (const auto & folder : {settings.gallery.last_folder, settings.exporting.folder, settings.importing.folder})
        names.addFolder(folder.value_or(fs::path()));
    names.addWord(std::wstring(settings.graphics_chip.id.begin(), settings.graphics_chip.id.end()), "<graphics chip>");
}

std::string describeSystem()
{
    std::string text;
    for (const std::string & fact : logging::facts())
        text += fact + "\r\n";
    return text;
}

fs::path newReport(const fs::path & folder)
{
    return folder / std::format("{}-{}-report-{:%Y-%m-%d-%H%M%S}.zip", model::PROGRAM_NAME, version(), core::localNow());
}
}

ReportFiles findReportFiles(const fs::path & settings_file)
{
    std::error_code ignored;
    return {.logs = logging::filesIn(logFolder(), logging::LOG_ENDING).size(),
        .crash_files = logging::filesIn(logFolder(), logging::CRASH_ENDING).size(),
        .has_settings = fs::exists(settings_file, ignored)};
}

model::Result<fs::path> writeProblemReport(const ReportOptions & options, const std::shared_ptr<core::FileSystem> & files)
{
    constexpr size_t EVERYTHING = std::numeric_limits<size_t>::max();
    PrivateNames names = privateNamesOfThisComputer();
    if (const auto settings = readSettings(*files, options.settings_file))
        addSettings(names, *settings);

    std::vector<Text> texts{{"system.txt", describeSystem()}};
    if (auto settings = files->read(options.settings_file, EVERYTHING))
        texts.push_back({"settings.json", std::move(*settings)});
    for (const fs::path & log : logging::filesIn(logFolder(), logging::LOG_ENDING))
        if (auto text = files->read(log, EVERYTHING))
            texts.push_back({"logs/" + core::toUtf8(log.filename()), std::move(*text)});

    if (options.folder.empty())
        return std::unexpected(model::Error{model::ErrorCode::NotFound, "there is no folder for the report"});
    const fs::path report = newReport(options.folder);
    ZipFile zip(core::saver(files), report);
    for (const Text & text : texts)
        zip.add(text.name, names.replaceIn(text.content));
    for (const fs::path & crash : logging::filesIn(logFolder(), logging::CRASH_ENDING))
        if (const auto dump = files->read(crash, EVERYTHING))
            zip.add("logs/" + core::toUtf8(crash.filename()), *dump);
    if (options.photo)
    {
        const auto photo = files->read(options.photo->path, EVERYTHING);
        if (!photo)
            return std::unexpected(photo.error());
        const std::string name = "photo/" + core::toUtf8(options.photo->path.filename());
        zip.add(name, *photo);
        core::EditFiles edits(files, core::defaultEditFolder());
        if (const auto own = edits.filesOf(*options.photo); own && !own->files.empty())
            if (const auto edit = files->read(own->files.front(), EVERYTHING))
                zip.add(name + std::string(model::EDIT_ENDING), names.replaceIn(*edit));
    }
    if (const auto written = zip.finish(); !written)
        return std::unexpected(written.error());
    return report;
}

fs::path desktopFolder()
{
#ifdef _WIN32
    PWSTR folder = nullptr;
    const HRESULT result = SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &folder);
    const fs::path desktop = SUCCEEDED(result) ? folder : L"";
    CoTaskMemFree(folder);
    return desktop;
#else
    const char * home = std::getenv("HOME");
    if (!home)
        return {};
    constexpr std::string_view START = "XDG_DESKTOP_DIR=\"$HOME/";
    std::error_code ignored;
    std::ifstream file(fs::path(home) / ".config/user-dirs.dirs");
    for (std::string line; std::getline(file, line);)
        if (line.starts_with(START) && line.ends_with('"'))
            if (const fs::path desktop = fs::path(home) / line.substr(START.size(), line.size() - START.size() - 1);
                fs::is_directory(desktop, ignored))
                return desktop;
    return fs::path(home) / "Desktop";
#endif
}
}
