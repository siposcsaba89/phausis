#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <vector>
#include <model/error.h>
#include "core/import_list.h"
#include "core/import_source.h"
#include "core/workspace.h"

namespace core
{
struct ImportOptions
{
    ImportTarget target;
    bool jpegs_in_subfolder = false; /// only those with a raw file on the source
};

/// Copies the wanted files as a job with one item for each file, and returns its number. Fails when the folder is missing or on
/// the source, when there is not enough room for everything, and while another import runs.
///
/// Each file gets a temporary name, is read back from the drive and compared, and only then it gets its name and its entry. The
/// raw file of a photo comes last. It has the times of the original where the folder can keep them, see
/// FileSystem::keepsDates(). Nothing is replaced: a name that is taken gets a number, the same for all files of a photo,
/// and a file that is there already with the same content only gets its entry. When a file fails, the others go on. A cancel
/// keeps the finished files.
void startImport(Workspace & workspace, std::shared_ptr<ImportSource> source, std::vector<ImportPhoto> photos,
    ImportOptions options, std::function<void(model::Result<uint64_t>)> done);

/// Remembers all photos in a folder and the folders inside as imported, with the time in the photo. A job with one item. It only
/// reads. What was found before a cancel stays, and reading again changes nothing.
model::Result<uint64_t> startReadingCollection(Workspace & workspace, std::filesystem::path folder);
}
