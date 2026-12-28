#pragma once

#include <cstdint>
#include <optional>
#include <model/file_reader.h>
#include <model/photo.h>
#include <rawdecode/rawdecode.h>

namespace rawio
{
/// Empty when the file has another format. The reader must live as long as the result.
std::optional<rawdecode::RawFile> openNative(const model::FileReader & file);

model::PhotoInfo nativeInfo(const rawdecode::RawFile & file);
std::vector<std::byte> nativeSamples(rawdecode::RawFile & file);
color::Orientation nativeOrientation(const rawdecode::RawFile & file);
model::Image nativePreview(rawdecode::RawFile & file, int32_t preferred_width);
}
