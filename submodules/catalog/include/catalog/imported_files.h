#pragma once

#include <filesystem>
#include <memory>
#include <core/imported_store.h>

namespace catalog
{
/// imported.db in the folder for the data of the user, not the one for caches.
std::filesystem::path defaultImportedFile();
/// The file is opened with the first call. A file that is damaged or from a newer version is never replaced.
std::shared_ptr<core::ImportedStore> openImportedFiles(std::filesystem::path file);
}
