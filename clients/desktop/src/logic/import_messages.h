#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include <core/import_list.h>
#include <core/jobs.h>
#include "logic/dialog_content.h"
#include "logic/import_photos.h"
#include "logic/texts.h"

namespace desktop
{
std::string amountText(const Texts & texts, const core::FileAmount & amount);
/// What is wanted of all when this is only a part, otherwise all.
std::string amountText(const Texts & texts, const core::FileAmount & wanted, const core::FileAmount & all);
/// One line for a day. The root is the folder with all photos, or empty.
DialogRow describeDay(const Texts & texts, const core::ImportDay & day, const ImportChoice & choice, const std::filesystem::path & root);
/// What is on the source beside the days. The photos are those that are wanted, a raw file and its JPEG are one.
std::vector<DialogRow> describeCounts(const Texts & texts, const core::ImportCounts & counts, const ImportChoice & choice,
    size_t photos = 0);
std::string startText(const Texts & texts, size_t files, size_t photos);
std::string doneNotice(const Texts & texts, const core::Job & job);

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
    bool has_several_days = false; /// they are in subfolders
    std::vector<std::filesystem::path> other_days; /// folders with imported photos that are not shown
};

/// Where the gallery shows them: the folder of the day, or the one around several days. The folder of the last day when that
/// would be the root with all photos. Empty when nothing was copied.
std::optional<ImportedPhotos> importedPhotos(const core::Job & job, const std::filesystem::path & root);
Message alsoImported(const std::vector<std::filesystem::path> & other_days);
}
