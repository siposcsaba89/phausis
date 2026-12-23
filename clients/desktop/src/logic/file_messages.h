#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>
#include <core/file_changes.h>
#include <core/jobs.h>
#include "logic/dialog_content.h"
#include "logic/texts.h"

namespace desktop
{
/// Sentences about files and folders for the user.
Message whyNotRenamed(const model::Error & error);
Message whyNoNewFolder(const model::Error & error);
Message couldNotDeleteFolder(const std::filesystem::path & folder, const model::Error & error);
Message couldNotMove(const model::Error & error);
Message isOnOtherDrive(const std::filesystem::path & folder);
/// Files that should have gone with the photo. Empty when there are none.
Message leftBehind(const std::vector<core::LeftFile> & left);
/// What a finished job of moving, recycling or tidying did. Empty when the user sees it anyway. The folder is where it
/// moved the photos.
Message describeResult(const core::Job & job, const std::filesystem::path & folder = {});

std::string sizeText(const Texts & texts, uint64_t bytes);
/// The JPEGs that are surely from the camera.
std::vector<std::filesystem::path> sureJpegs(const core::PairedJpegs & found);
/// How many JPEGs would move, how many stay, and why.
std::vector<DialogRow> describePairs(const Texts & texts, const core::PairedJpegs & found);
}
