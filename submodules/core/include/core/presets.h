#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include <model/edit.h>
#include <model/error.h>
#include "core/commands.h"
#include "core/file_system.h"
#include "core/workspace.h"

namespace core
{
struct UnreadablePreset
{
    std::string name;
    model::Error error; /// Unsupported: a newer version has saved it
};

struct PresetList
{
    std::vector<CopiedSettings> presets; /// sorted by name
    std::vector<UnreadablePreset> unreadable;
};

/// Named settings, each in a file of its own. The name is the one of the file. Every call reads the folder again, because
/// other programs can change it. For any thread.
class PresetFiles
{
public:
    PresetFiles(std::shared_ptr<FileSystem> files, std::filesystem::path folder);

    model::Result<PresetList> list();
    model::Result<CopiedSettings> read(const std::string & name);
    /// AlreadyExists when there is one with this name, unless it may be replaced.
    model::Result<void> save(const std::string & name, const CopiedSettings & settings, bool replace);
    /// Never replaces another one.
    model::Result<void> rename(const std::string & name, const std::string & new_name);
    model::Result<void> remove(const std::string & name);
private:
    model::Result<std::vector<std::filesystem::path>> names();
    /// As it is on the disk. Nothing when there is none.
    model::Result<std::optional<std::filesystem::path>> find(const std::filesystem::path & file_name);
    model::Result<std::filesystem::path> existing(const std::string & name);
    model::Result<CopiedSettings> readFile(const std::filesystem::path & file_name);

    std::shared_ptr<FileSystem> m_files;
    std::filesystem::path m_folder;
    std::mutex m_mutex;
};

std::filesystem::path defaultPresetFolder();

/// What a preset takes from a photo when nobody chooses: all but the settings that belong to one photo, its crop, its
/// white balance and its spots.
std::set<model::ParamId> usualPresetSettings();

/// These functions work in the background, and the completion comes from Workspace::runPending().
void listPresets(Workspace & workspace, std::function<void(model::Result<PresetList>)> done);
void readPreset(Workspace & workspace, std::string name, std::function<void(model::Result<CopiedSettings>)> done);
/// Of the settings the photo has now.
void savePreset(Workspace & workspace, model::PhotoId photo, std::string name, std::set<model::ParamId> settings, bool replace,
    std::function<void(model::Result<void>)> done);
void renamePreset(Workspace & workspace, std::string name, std::string new_name, std::function<void(model::Result<void>)> done);
void deletePreset(Workspace & workspace, std::string name, std::function<void(model::Result<void>)> done);
/// As pasteSettings().
void applyPreset(Workspace & workspace, model::PhotoId photo, std::string name, Origin origin, CommandDone done);
/// Starts a job as startCopy() does.
void startPreset(Workspace & workspace, std::string name, std::vector<model::PhotoId> photos, Actor actor,
    std::function<void(model::Result<uint64_t>)> done);
}
