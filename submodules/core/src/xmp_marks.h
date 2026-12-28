#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include <core/file_system.h>
#include <core/mark.h>
#include <model/photo.h>

namespace core
{
/// The stars that Lightroom, Bridge, darktable and others keep in XMP files beside the photos. These files are only read.
/// Several threads can use it at once.
class XmpMarks
{
public:
    /// Gets a file that cannot be read, and the reason, once for each file.
    using Report = std::function<void(const std::filesystem::path &, const std::string &)>;
    /// By their names without the ending, see nameKey().
    using Names = std::map<std::filesystem::path::string_type, std::filesystem::path>;

    XmpMarks(std::shared_ptr<FileSystem> files, Report report);

    static Names namesIn(const std::vector<std::filesystem::path> & names);
    /// From IMG_1.CR2.xmp, or when that has no rating from IMG_1.xmp. Without both there is no mark. Empty when it is not known,
    /// because a file cannot be read.
    std::optional<Mark> read(const model::PhotoId & photo, const Names & names);
private:
    void note(const std::filesystem::path & file, const std::string & reason);

    std::shared_ptr<FileSystem> m_files;
    Report m_report;
    std::mutex m_mutex;
    std::set<std::filesystem::path> m_noted;
};
}
