#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <core/photo_catalogue.h>

namespace catalog
{
/// catalogue.db beside the thumbnails, in the cache folder of the user.
std::filesystem::path defaultCatalogueFile();
/// The file is opened with the first call. A damaged one is replaced, and without a usable one nothing is known. The
/// report gets one message when something is wrong, from any thread.
std::shared_ptr<core::PhotoCatalogue> openCatalogue(std::filesystem::path file,
    std::function<void(const std::string &)> report = {});
}
