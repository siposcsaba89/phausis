#pragma once

#include <cstddef>
#include <optional>
#include <vector>
#include <color/output_space.h>
#include <model/image.h>
#include <model/metadata.h>
#include "tiff_directory.h"

namespace rawio
{
/// Maker, model, upright orientation and the name of this program.
void addCamera(Directory & root, const model::Metadata & metadata);
/// Appends the directory and the EXIF directory it points to.
void appendWithExif(Bytes & tiff, Directory & root, const model::Metadata & metadata, model::Size size, std::optional<color::OutputSpace> colours);
/// The JPEG must come from the encoder, which starts it with a JFIF segment.
void insertExif(std::vector<std::byte> & jpeg, const model::Metadata & metadata, model::Size size, std::optional<color::OutputSpace> colours);
}
