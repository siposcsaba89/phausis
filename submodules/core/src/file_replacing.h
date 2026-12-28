#pragma once

#include <filesystem>
#include <vector>
#include <core/file_system.h>

namespace core
{
/// The name of a file while another one takes its place. Always the same, so that the next run of the program finds it.
std::filesystem::path nameOfOld(std::filesystem::path file);

/// Gives a complete file the name of another one and removes that. A crash leaves the old or the new file, but where
/// nothing can be replaced in one step perhaps the old one as nameOfOld(). bringBack() can run at the same time.
model::Result<void> replaceFile(FileSystem & files, const std::filesystem::path & from, const std::filesystem::path & to);

/// Only for the one that saves the file: ends a replacing that a crash has cut off, so that nameOfOld() is free. The only
/// complete file is never removed.
void tidy(FileSystem & files, const std::filesystem::path & file);

/// For a file that was not found. True when it is worth to look again. Never replaces or removes anything.
bool bringBack(FileSystem & files, const std::filesystem::path & file);

/// The same for the names of a folder, which get the new names. Without an old name there it does not touch the disk.
void bringBackAll(FileSystem & files, const std::filesystem::path & folder, std::vector<std::filesystem::path> & names);
}
