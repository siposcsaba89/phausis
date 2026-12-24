#pragma once

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <memory>
#include <vector>
#include <model/error.h>
#include <model/image.h>
#include "core/import_source.h"
#include "core/workspace.h"

namespace core
{
struct ImportPreview
{
    struct Jpeg
    {
        model::Size size;
        std::vector<std::byte> data;
    };

    std::filesystem::path file;
    model::Result<Jpeg> jpeg;
};

/// The small pictures that the source has ready, in the given order and upright as far as the source tells it. A file without
/// one has an error of its own. Fails as a whole when the source cannot be read, with Disconnected when no file and no picture
/// comes for longest_silence.
void readImportPreviews(Workspace & workspace, std::shared_ptr<ImportSource> source, std::vector<std::filesystem::path> files,
    std::function<void(model::Result<std::vector<ImportPreview>>)> done, std::chrono::milliseconds longest_silence = std::chrono::seconds(30));
}
