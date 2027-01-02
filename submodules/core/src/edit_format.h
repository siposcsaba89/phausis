#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include "core/commands.h"
#include "core/edit_files.h"

namespace core
{
/// The highest known one. A file gets 2 only when a step of its history has gradients, so older versions can edit all others.
inline constexpr int FORMAT_VERSION = 2;
inline constexpr int PRESET_FORMAT_VERSION = 1;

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

/// Of a preset. Without its name, because it is the one of the file.
std::string toText(const CopiedSettings & preset);
/// Unsupported when a newer version has saved it.
model::Result<CopiedSettings> parsePreset(std::string_view text);

std::string_view toText(Actor actor);
std::string_view toText(Flag flag);

inline constexpr uint64_t HASH_START = 0xcbf29ce484222325u;
/// For data in pieces, the hash of the pieces before is the start of the next.
uint64_t hashOf(std::string_view data, uint64_t start = HASH_START);
std::string toHex(uint64_t value);
}
