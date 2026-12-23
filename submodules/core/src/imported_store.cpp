#include "core/imported_store.h"

#include <algorithm>
#include <filesystem>
#include "file_names.h"

namespace core
{
namespace
{
const std::chrono::seconds SAME_TIME{2};
/// The numbers of a camera start again after 9999.
const std::chrono::seconds SAME_NUMBER = std::chrono::days(1);

std::filesystem::path::string_type keyOf(const std::string & name)
{
    return nameKey(std::u8string(name.begin(), name.end()));
}
}

bool isImported(const std::string & name, std::optional<std::chrono::local_seconds> time,
    std::span<const ImportedFile> entries)
{
    return std::ranges::any_of(entries, [&, key = keyOf(name)](const ImportedFile & entry) {
        const auto distance = time && entry.time ? std::optional(std::chrono::abs(*time - *entry.time)) : std::nullopt;
        // Only in the collection a photo can have another name. Raw files that are not compressed all have the same size, so
        // with other entries the time alone would hide the rest of a burst after an import that was interrupted.
        return keyOf(entry.name) == key ? !distance || *distance <= SAME_NUMBER :
            entry.origin == ImportOrigin::Collection && distance && *distance <= SAME_TIME;
    });
}
}
