#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <core/file_system.h>
#include <model/error.h>
#include <model/photo.h>

namespace common
{
struct ReportFiles
{
    size_t logs = 0;
    size_t crash_files = 0;
    bool has_settings = false;
};

/// What a problem report would have now.
ReportFiles findReportFiles(const std::filesystem::path & settings_file);

struct ReportOptions
{
    std::filesystem::path settings_file;
    std::filesystem::path folder; /// where the report goes
    std::optional<model::PhotoId> photo; /// goes with its edits into the report as it is
};

/// Writes one ZIP file with logs, crash files, settings and the data of the computer, for the user to send. Private names
/// are taken out of all texts. Nothing is sent. Blocks, so it belongs on a worker.
model::Result<std::filesystem::path> writeProblemReport(const ReportOptions & options, const std::shared_ptr<core::FileSystem> & files);

/// Empty when Windows does not tell it.
std::filesystem::path desktopFolder();
}
