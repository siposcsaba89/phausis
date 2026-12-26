#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>
#include <model/error.h>
#include <model/photo.h>
#include "core/jpeg_pairs.h"
#include "core/moved_files.h"
#include "core/workspace.h"

namespace core
{
/// A photo takes its edit, its sidecar files and the JPEG of the camera with it. Nothing is ever replaced: when one of the
/// new names exists, the photo stays with all its files. A photo with an open edit session is Busy. The photo is not
/// loaded for it, so damaged photos and those of unknown cameras move too, and a saved edit that cannot be read.
using FilesMoved = std::function<void(model::Result<MovedFiles>)>;

/// The new name comes without the extension, which stays. A renamed photo has a group, as with startRenaming().
void renamePhoto(Workspace & workspace, model::PhotoId photo, std::string name, FilesMoved done);

/// These functions start a job and return its number. The folder must exist. To another drive a photo is copied with all its
/// files, the copies are read back and compared, and then the originals are deleted for good. When one file fails, the photo
/// stays whole in the old place. A cancel also stops in the middle of a photo, as long as nothing was deleted.
model::Result<uint64_t> startMoving(Workspace & workspace, std::vector<model::PhotoId> photos,
    std::filesystem::path folder);
/// The client must have asked the user. Files that the recycle bin would not keep stay where they are.
model::Result<uint64_t> startRecycling(Workspace & workspace, std::vector<model::PhotoId> photos);

struct PairedJpegs
{
    std::vector<PairedJpeg> pairs;
    std::vector<std::filesystem::path> unread_folders;
};

/// Changes nothing.
void listPairedJpegs(Workspace & workspace, std::filesystem::path folder, bool with_subfolders,
    std::function<void(model::Result<PairedJpegs>)> done);
/// The same for exactly these folders. Fails when the first one cannot be read.
void listPairedJpegs(Workspace & workspace, std::vector<std::filesystem::path> folders,
    std::function<void(model::Result<PairedJpegs>)> done);
/// Each JPEG goes to a folder of this name beside it, which is made when it is missing. A JPEG that is not surely the one
/// of the camera stays, whatever an earlier list said.
model::Result<uint64_t> startMovingJpegs(Workspace & workspace, std::vector<std::filesystem::path> jpegs,
    std::string subfolder);
}
