#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <core/file_system.h>
#include <core/import_places.h>
#include <core/workspace.h>
#include <model/photo.h>
#include <model/render.h>
#include "common/data_lock.h"

namespace common
{
class WorkLog;

/// The workspace with everything around it except the renderer, the same for the window, the command line and MCP.
class Program
{
public:
    /// All photo folders are reached through the files. For wake see core::Services. The catalogue is the file to use instead
    /// of the one of the user. With the gallery history of an earlier program its groups can still be undone.
    Program(DataLock lock, std::shared_ptr<core::FileSystem> files, std::shared_ptr<model::Renderer> renderer,
        std::function<void()> wake,
        std::shared_ptr<core::GalleryHistory> gallery = std::make_shared<core::GalleryHistory>(),
        std::shared_ptr<core::ImportPlaces> places = core::systemImportPlaces(),
        std::optional<std::filesystem::path> catalogue = {});
    ~Program();

    core::Workspace & workspace();
    /// One message for each profile file that was left out.
    const std::vector<std::string> & profileProblems() const;
private:
    core::Services services(std::shared_ptr<core::FileSystem> files, std::shared_ptr<model::Renderer> renderer,
        std::function<void()> wake, std::shared_ptr<core::GalleryHistory> gallery, std::shared_ptr<core::ImportPlaces> places,
        std::optional<std::filesystem::path> catalogue);

    DataLock m_lock;
    std::vector<std::string> m_profile_problems;
    core::Workspace m_workspace;
    std::unique_ptr<WorkLog> m_work_log;
};

/// The folder of the program file, with the folders "profiles" and "lenses" in it.
std::filesystem::path programFolder();
/// For an app of Android, whose program file belongs to the system. Before anything else of PixelLight is used.
void setProgramFolder(std::filesystem::path folder);

/// Reads the photos. All of them use the same lens data.
std::shared_ptr<model::PhotoSource> openPhotoFiles(std::shared_ptr<core::FileSystem> files);
/// Reads the lens data, which otherwise the first photo waits for. Blocks, so it belongs on a worker.
void readLensData();

/// What a client should tell about an event, without names from files. Empty when it is no problem.
std::string_view problemOf(core::EventType type);
/// Such as "not_found".
std::string_view nameOf(model::ErrorCode code);
}
