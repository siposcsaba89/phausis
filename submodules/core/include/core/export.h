#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>
#include <color/output_space.h>
#include <model/error.h>
#include <model/image_writer.h>
#include <model/photo.h>
#include "core/export_files.h"
#include "core/workspace.h"

namespace core
{
struct ExportOptions
{
    std::filesystem::path folder; /// must exist
    std::optional<int32_t> longest_side = {}; /// at most, empty: the size of the photo
    ImageOptions image = {}; /// the colours and the metadata are filled in
    color::OutputSpace colours = color::OutputSpace::Srgb; /// ProPhoto only as a TIFF, because 8 bits are too coarse for it
    bool replace = false; /// files that Phausis exported before and nobody has changed since
};

/// Starts a job that writes each photo as an image file with its name, and returns the number of the job. A photo is exported with
/// the edit it has now, so the user can go on editing.
model::Result<uint64_t> startExport(Workspace & workspace, std::vector<model::PhotoId> photos, ExportOptions options);
}
