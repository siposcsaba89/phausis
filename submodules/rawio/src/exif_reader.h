#pragma once

#include <cstdint>
#include <vector>
#include <model/file_reader.h>
#include <model/photo.h>

namespace rawio
{
/// Reads only the segments before the image. A JPEG without EXIF gives an empty result.
model::JpegInfo readJpegInfo(const model::FileReader & file);

struct JpegThumbnail
{
    std::vector<uint8_t> jpeg;
    color::Orientation orientation = color::Orientation::Normal;
};
/// The one in the EXIF data. A JPEG without it is read completely and is its own thumbnail.
JpegThumbnail readJpegThumbnail(const model::FileReader & file);

struct JpegHeader
{
    model::Size size;
    color::Orientation orientation = color::Orientation::Normal;
    model::Metadata metadata;
    bool is_adobe_rgb = false; /// the camera says so, even without a colour profile
};
/// Damaged EXIF data is no error.
JpegHeader readJpegHeader(const model::FileReader & file);
std::vector<uint8_t> readAll(const model::FileReader & file);
}
