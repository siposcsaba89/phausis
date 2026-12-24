#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>
#include <model/error.h>

namespace core
{
enum class ImportOrigin
{
    Import, /// the copy was read back and compared
    Collection, /// was in the folders of the user already, perhaps with a new name
    Marked /// the user does not want it
};

/// A file of a camera that does not need to be imported any more. It stays when the photo is renamed, moved or deleted.
struct ImportedFile
{
    std::string name; /// with extension: on the source, or in the collection
    uint64_t size = 0;
    std::optional<std::chrono::local_seconds> time = {}; /// when it was taken, on the clock of the camera
    std::string camera = {}; /// the model, empty when it is not known
    std::string hash = {}; /// of the finished copy, empty when it was not read
    ImportOrigin origin = ImportOrigin::Import;

    bool operator==(const ImportedFile &) const = default;
};

/// Remembers one entry for each file. It cannot be made again, so a problem is an error and never an empty answer. Calls
/// block and can come from several threads at once.
class ImportedStore
{
public:
    virtual ~ImportedStore() = default;

    /// All entries with this size.
    virtual model::Result<std::vector<ImportedFile>> find(uint64_t size) = 0;
    /// Of all entries.
    virtual model::Result<size_t> count() = 0;
    /// All or none, and on the disk when it returns. Of two entries with the same name, size and time the one of an import
    /// stays, otherwise the older one. Returns the number of entries that were written.
    virtual model::Result<size_t> add(std::span<const ImportedFile> files) = 0;
    /// Forgets entries with the same name, size and time, but only marked ones. Returns their number.
    virtual model::Result<size_t> removeMarked(std::span<const ImportedFile> files) = 0;
};

/// Whole hours apart is the same too: a card in a reader shows its times shifted in another time zone or in winter. Uncompressed
/// raws of two cameras can have the same name, size and day, so nothing else is.
bool isSameTime(std::chrono::local_seconds a, std::chrono::local_seconds b);

/// The entries are those with the size of the file. The time of a video can be its start or its end, so there a day is enough.
bool isImported(const std::string & name, std::optional<std::chrono::local_seconds> time,
    std::span<const ImportedFile> entries);
}
