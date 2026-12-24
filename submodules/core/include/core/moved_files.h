#pragma once

#include <filesystem>
#include <string>
#include <vector>
#include "core/history.h"

namespace core
{
struct LeftFile
{
    std::filesystem::path file; /// where it is
    std::string reason;
    bool failed = false; /// it should have gone with the photo
};

/// What a move, a rename or the recycle bin did with one photo.
struct MovedFiles
{
    std::filesystem::path photo; /// its new path, empty in the recycle bin
    /// Files that went with it: their new paths, or the old ones when they are in the recycle bin.
    std::vector<std::filesystem::path> others = {};
    std::vector<LeftFile> left = {}; /// files that seem to belong to the photo and stayed
    /// The photo is on another drive with all its files, but the originals could not be deleted and are in left. Both are
    /// photos of their own now, each with its edit.
    bool is_copy = false;
    /// It could get neither the wanted name nor its old one, because they are in use now or the disk did not allow it.
    bool has_other_name = false;
    GroupId group = GroupId::None; /// takes back a renamePhoto(), see startUndo()

    bool isComplete() const; /// nothing failed
};
}
