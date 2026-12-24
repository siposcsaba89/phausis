#include "core/imported_store.h"

#include <algorithm>
#include <filesystem>
#include "core/jpeg_pairs.h"
#include "file_names.h"

namespace core
{
namespace
{
const std::chrono::seconds SAME_TIME{2};
const std::chrono::seconds LONGEST_SHIFT = std::chrono::days(1);

std::filesystem::path::string_type keyOf(const std::string & name)
{
    return nameKey(std::u8string(name.begin(), name.end()));
}
}

bool isSameTime(std::chrono::local_seconds a, std::chrono::local_seconds b)
{
    const auto distance = std::chrono::abs(a - b);
    return distance <= SAME_TIME || (distance <= LONGEST_SHIFT && distance % std::chrono::hours(1) == std::chrono::seconds(0));
}

bool isImported(const std::string & name, std::optional<std::chrono::local_seconds> time,
    std::span<const ImportedFile> entries)
{
    const bool is_video = isVideoName(std::u8string(name.begin(), name.end()));
    return std::ranges::any_of(entries, [&, key = keyOf(name)](const ImportedFile & entry) {
        const auto distance = time && entry.time ? std::optional(std::chrono::abs(*time - *entry.time)) : std::nullopt;
        // Only in the collection a photo can have another name. Raw files that are not compressed all have the same size, so
        // with other entries the time alone would hide the rest of a burst after an import that was interrupted.
        return keyOf(entry.name) == key ? !distance || (is_video ? *distance <= LONGEST_SHIFT : isSameTime(*time, *entry.time)) :
            entry.origin == ImportOrigin::Collection && distance && *distance <= SAME_TIME;
    });
}
}
