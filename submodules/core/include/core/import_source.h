#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <model/error.h>
#include <model/photo.h>
#include "core/file_system.h"

namespace core
{
struct SourceFile
{
    std::filesystem::path path; /// for the user, and to know which files lie in the same folder
    std::string id = {}; /// for the source itself, only valid while it is open
    uint64_t size = 0;
    std::optional<std::chrono::local_seconds> time = {}; /// when it was taken, on the clock of the camera
    FileTimes times = {}; /// for the copy
};

/// A camera, a card or a folder. It has no function that changes or deletes anything there. Calls can hang, so the core makes
/// them on a thread that it can leave alone. Except for cancel() only one call comes at a time.
class ImportSource
{
public:
    virtual ~ImportSource() = default;

    /// Calls on_file for every file in all folders, also for videos and others. False stops it with Cancelled. Returns the
    /// folders that could not be read.
    virtual model::Result<std::vector<std::filesystem::path>> list(const std::function<bool(SourceFile)> & on_file) = 0;
    /// Gives the whole file once from start to end. An error of the sink stops it and becomes the result.
    virtual model::Result<void> read(const SourceFile & file, const DataSink & sink) = 0;
    /// The small picture that the camera or the file has ready. Unsupported when there is none.
    virtual model::Result<model::StoredThumbnail> readThumbnail(const SourceFile & file);
    /// Whether a copy on the disk is the same as the original. Unsupported when the source would have to send the file again.
    virtual model::Result<bool> isSame(const SourceFile & file, const std::filesystem::path & copy, const CopyProgress & progress);
    /// From any thread. The call that runs now ends with Cancelled as soon as the device lets it. It returns at
    /// once, can come again and again, and does nothing when no call runs.
    virtual void cancel() = 0;
    /// Grows while a call goes on that has nothing to give yet, so nobody takes the source for silent. From any thread.
    virtual uint64_t signsOfLife() const { return 0; }
    /// Where the files are on the disk, empty for a camera.
    virtual std::filesystem::path folder() const;
};

/// A memory card or any other folder with everything inside. The time is the one when the file was created. When it was created
/// after it was written, it is a copy, and the time comes from the photo itself. Without photos it is then the one of writing.
std::shared_ptr<ImportSource> openFolderSource(std::shared_ptr<FileSystem> disk, std::shared_ptr<model::PhotoSource> photos,
    std::filesystem::path folder);
}
