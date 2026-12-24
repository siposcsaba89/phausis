#pragma once

#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <set>
#include <variant>
#include <model/error.h>
#include <model/image.h>
#include <model/image_writer.h>
#include "core/file_system.h"

namespace core
{
/// The kind of the file and how it is written.
using ImageOptions = std::variant<model::JpegOptions, model::TiffOptions>;

struct ExportTarget
{
    std::filesystem::path folder;
    std::filesystem::path name; /// without extension
    bool replace = false; /// only a file that PixelLight wrote and nobody has changed since
};

/// The list of all PixelLight programs of this user.
std::filesystem::path defaultExportList();

/// Writes exported images and remembers which files it wrote. All other files count as foreign and are never replaced, so
/// losing the list is safe. Calls block, so they belong on a worker, and can come from several workers at once.
class ExportFiles
{
public:
    ExportFiles(std::shared_ptr<FileSystem> files, std::filesystem::path list_file);

    /// Returns the file it has written. When the name is taken it uses another one. The files in keep are not replaced, and
    /// the new one is added. Calls that share this list must use the same object.
    model::Result<std::filesystem::path> write(model::ImageWriter & writer, const model::Image & image,
        const ImageOptions & options, const ExportTarget & target, std::set<std::filesystem::path> & keep);
    /// True for every path in the list, also when the file has changed since. Fails when the list is damaged.
    model::Result<bool> wasExported(const std::filesystem::path & file);
private:
    bool isOwn(const std::filesystem::path & file);
    void remember(const std::filesystem::path & file);

    std::shared_ptr<FileSystem> m_files;
    std::filesystem::path m_list_file;
    std::mutex m_mutex;
    std::condition_variable m_written;
    std::set<std::filesystem::path> m_writing; /// their names are taken, although the files do not exist yet
};
}
