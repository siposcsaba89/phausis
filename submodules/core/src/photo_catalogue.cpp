#include "core/photo_catalogue.h"

#include <algorithm>
#include <cctype>

namespace core
{
namespace
{
bool startsWith(const std::string & text, const std::string & start)
{
    return text.size() >= start.size() && std::equal(start.begin(), start.end(), text.begin(), [](unsigned char a, unsigned char b) {
        return std::tolower(a) == std::tolower(b);
    });
}
}

std::string cameraName(const model::Metadata & metadata)
{
    const std::string maker = metadata.make.substr(0, metadata.make.find(' '));
    if (metadata.model.empty() || startsWith(metadata.model, maker))
        return metadata.model;
    return maker + " " + metadata.model;
}

PhotoDetails detailsOf(const model::Metadata & metadata)
{
    PhotoDetails details{{}, cameraName(metadata), metadata.lens, metadata.iso, metadata.shutter_seconds, metadata.aperture,
        metadata.focal_length};
    if (metadata.capture_time)
        details.capture_time = metadata.capture_time->local;
    return details;
}

PhotoFile fileOf(const ListedPhoto & photo)
{
    return {photo.photo.path, photo.size, photo.time};
}

bool isInFolder(const std::filesystem::path & folder, const std::filesystem::path & path)
{
    return std::mismatch(folder.begin(), folder.end(), path.begin(), path.end()).first == folder.end();
}
}
