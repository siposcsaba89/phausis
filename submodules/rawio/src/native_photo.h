#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <model/photo.h>
#include <rawdecode/rawdecode.h>

namespace rawio
{
/// Empty when the file has another format.
std::optional<rawdecode::RawFile> openNative(const std::filesystem::path & path);

model::PhotoInfo nativeInfo(const rawdecode::RawFile & file);
std::vector<std::byte> nativeSamples(rawdecode::RawFile & file);
color::Orientation nativeOrientation(const rawdecode::RawFile & file);
model::Image nativePreview(rawdecode::RawFile & file, int32_t preferred_width);
}
