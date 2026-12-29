#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
#include <core/file_changes.h>
#include <core/jobs.h>
#include "logic/dialog_content.h"
#include "logic/texts.h"

namespace desktop
{
/// Sentences about files and folders for the user.
Message whyNotRenamed(const std::filesystem::path & photo, const model::Error & error);
Message whyNoNewFolder(const model::Error & error);
Message couldNotDeleteFolder(const std::filesystem::path & folder, const model::Error & error);
Message couldNotMove(const model::Error & error);
/// Files that should have gone with the photo. Empty when there are none.
Message leftBehind(const std::vector<core::LeftFile> & left);
Message whyNotThisFolder(const model::Error & error);
/// What a finished job of moving, recycling, tidying or exporting did. Empty when the user sees it anyway. The folder is where it
/// moved the photos or wrote the files, as the user sees it.
Message describeResult(const core::Job & job, const std::string & folder = {});

/// The same for a job that renamed photos, or gave them their old names back.
Message describeRenaming(const core::Job & job, bool back);

/// The dialog while a job runs.
DialogContent describeProgress(const Texts & texts, const core::Job & job, std::function<void()> cancel);
/// The first names of a list.
std::string namesOf(const std::vector<model::PhotoId> & photos);

std::string sizeText(const Texts & texts, uint64_t bytes);
/// The JPEGs that are surely from the camera.
std::vector<std::filesystem::path> sureJpegs(const core::PairedJpegs & found);
/// How many JPEGs would move, how many stay, and why.
std::vector<DialogRow> describePairs(const Texts & texts, const core::PairedJpegs & found);
}
