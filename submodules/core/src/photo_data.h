#pragma once

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <model/error.h>
#include <model/photo.h>

namespace core
{
struct PhotoData
{
    std::optional<std::chrono::local_seconds> time; /// when it was taken
    std::string camera; /// the model
};

/// What a raw file or a JPEG says about itself, whatever its name is. Throws nothing.
model::Result<PhotoData> readPhotoData(model::PhotoSource & photos, const std::filesystem::path & file, bool is_raw);
}
