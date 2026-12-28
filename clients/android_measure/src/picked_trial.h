#pragma once

#include <filesystem>

/// Tries the file system for folders that the user has picked. The folders are made-up paths, see picked/documents.h.
namespace measure
{
/// What core::FileSystem promises, and what core does with it. Works in new folders inside this one, which stay.
void pickedFiles(const std::filesystem::path & folder, const std::filesystem::path & own);
/// Saves an edit and an export over old ones and is killed before the change with this number, or in the middle of it.
void pickedKill(const std::filesystem::path & folder, int step, bool in_the_middle);
/// What such a kill has left: whole files, and the next save works.
void pickedAfterKill(const std::filesystem::path & folder);
/// Times for listing, opening and saving.
void pickedTimes(const std::filesystem::path & folder, const std::filesystem::path & photo);
}
