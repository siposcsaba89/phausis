#pragma once

#include <filesystem>
#include <memory>
#include <span>
#include <vector>
#include <core/imported_store.h>

namespace catalog
{
/// imported.db in the folder for the data of the user, not the one for caches.
std::filesystem::path defaultImportedFile();
/// The file is opened with the first call. A file that is damaged or from a newer version is never replaced.
std::shared_ptr<core::ImportedStore> openImportedFiles(std::filesystem::path file);

/// A new, complete file, also while the original is open.
model::Result<void> copyImportedFiles(const std::filesystem::path & file, const std::filesystem::path & copy);
/// For a copy that can come from anybody.
model::Result<std::vector<core::ImportedFile>> readImportedCopy(const std::filesystem::path & copy);
/// All or none. Entries that are there already stay as they are. Returns the number of new ones.
model::Result<size_t> addMissingImports(const std::filesystem::path & file, std::span<const core::ImportedFile> files);
}
