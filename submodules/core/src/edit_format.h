#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include "core/edit_files.h"

namespace core
{
inline constexpr int FORMAT_VERSION = 1;

struct ParsedEdit
{
    std::optional<SavedEdit> edit; /// empty only when a newer version has another layout
    std::optional<PhotoFingerprint> fingerprint;
    std::optional<uint64_t> replaces;
    bool newer = false;
};

/// A file in the fallback folder names the content of the file beside the photo that it replaces.
std::string toText(const SavedEdit & edit, const std::optional<PhotoFingerprint> & fingerprint,
    std::optional<uint64_t> replaces = std::nullopt);
model::Result<ParsedEdit> parseEdit(std::string_view text);

std::string_view toText(Actor actor);
std::string_view toText(Flag flag);

uint64_t hashOf(std::string_view data);
std::string toHex(uint64_t value);
}
