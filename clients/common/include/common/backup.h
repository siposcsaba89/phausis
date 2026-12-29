#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <common/settings.h>
#include <core/file_system.h>
#include <core/imported_store.h>
#include <model/error.h>

namespace common
{
/// What the user has made and what is not beside the photos, read completely and checked.
struct Backup
{
    struct File
    {
        std::filesystem::path name;
        std::string text;
    };

    std::string version;
    std::string date;
    std::vector<File> edits;
    std::vector<File> presets;
    std::vector<File> looks;
    std::optional<std::string> look_choices;
    std::vector<core::ImportedFile> imported;
    std::optional<Settings> settings;
};

struct BackupPlaces
{
    std::filesystem::path data = core::applicationDataFolder();
    std::filesystem::path settings_file = defaultSettingsFile();
};

struct WrittenBackup
{
    std::filesystem::path file;
    Backup content;
    size_t left_out = 0; /// files that cannot be read, are too large or whose name is not allowed on every system
};

struct RestoredBackup
{
    struct Counts
    {
        size_t added = 0;
        size_t renamed = 0; /// added under a new name
        size_t same = 0;
        size_t kept = 0; /// the other one that was there has stayed
        size_t unusable = 0;
    };

    Counts edits, presets, looks, imported;
    std::optional<model::Error> problem; /// it has ended there. What was added stays, and a second try adds only the rest
};

/// These block, so they belong on a worker. The caller must hold the DataLock. Writing gives OutOfMemory when there is too much for
/// one backup.
model::Result<WrittenBackup> writeBackup(const BackupPlaces & places, const std::filesystem::path & folder,
    const std::shared_ptr<core::FileSystem> & files);
/// The file can come from anybody. Unsupported when a newer version has made it.
model::Result<Backup> readBackup(const BackupPlaces & places, const std::filesystem::path & file, core::FileSystem & files);
/// Only adds, and does not touch the settings.
RestoredBackup restoreBackup(const BackupPlaces & places, const Backup & backup, core::FileSystem & files);

Settings withoutMissingFolders(Settings settings, core::FileSystem & files);
/// Permissions and what belongs to one computer stay as they are now.
Settings restoredSettings(const Settings & now, Settings backup);
/// For the end of a window whose parts have written their sections as they knew them before the restore. A section with a later
/// change of the user stays.
Settings restoredAgain(Settings now, const Settings & before, const Settings & backup);
}
