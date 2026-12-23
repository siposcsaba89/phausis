#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include <core/import_list.h>
#include <core/jobs.h>
#include "logic/dialog_content.h"
#include "logic/texts.h"

namespace desktop
{
/// Which of the new files the user wants.
struct ImportChoice
{
    core::PairChoice files = core::PairChoice::Both;
    bool videos = false;
    core::ImportDays left_out = {};
    bool leaves_out_unknown = false; /// the files whose day the source does not know

    bool isWanted(const core::ImportDay & day) const;
    /// Whether it is wanted or not.
    core::FileAmount newFiles(const core::ImportDay & day) const;
    core::FileAmount wantedFiles(const core::ImportCounts & counts) const;
    core::ImportSelection selection(const core::ImportCounts & counts) const;
};

std::string amountText(const Texts & texts, const core::FileAmount & amount);
/// One line for a day. The root is the folder with all photos, or empty.
DialogRow describeDay(const Texts & texts, const core::ImportDay & day, const ImportChoice & choice, const std::filesystem::path & root);
/// What is on the source beside the days.
std::vector<DialogRow> describeCounts(const Texts & texts, const core::ImportCounts & counts, const ImportChoice & choice);

Message whyNotListed(const model::Error & error);
Message whyNotStarted(const model::Error & error);
Message whyNotRead(const model::Error & error);

/// What a finished import did, with a list of the files that have a problem. Without buttons.
DialogContent describeImport(const Texts & texts, const core::Job & job);
bool isSourceGone(const core::Job & job);
/// What reading the present photos has found.
Message describeCollection(const core::Job & job);

struct ImportedPhotos
{
    std::filesystem::path folder;
    std::vector<std::filesystem::path> photos; /// raw files that were copied now, the newest first
};

/// Where the gallery shows them: the folder of the day, or the one around several days. The folder of the last day when that
/// would be the root with all photos, or when the photos in subfolders are not shown. Empty when nothing was copied.
std::optional<ImportedPhotos> importedPhotos(const core::Job & job, const std::filesystem::path & root, bool with_subfolders);
}
