#include "look_request.h"

#include <algorithm>
#include <utility>
#include "core/edit_files.h"
#include "core/jpeg_pairs.h"
#include "exceptions.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
model::Error stopped()
{
    return {model::ErrorCode::Cancelled, "learning the look was stopped"};
}

model::Result<void> addPhotos(const LookSources & sources, const fs::path & folder, bool with_subfolders,
    const std::atomic<bool> & stop, std::vector<model::PhotoId> & photos)
{
    if (stop)
        return std::unexpected(stopped());
    auto names = sources.disk->fileNames(folder);
    if (!names)
        return std::unexpected(names.error());
    std::ranges::sort(*names);
    for (const fs::path & name : *names)
        if (isPhotoName(name) && !isSameName(name.extension(), ".dng")) // its preview is often not from the camera
            photos.push_back({folder / name});
    if (!with_subfolders)
        return {};
    auto inside = sources.disk->folderNames(folder).value_or(std::vector<fs::path>());
    std::ranges::sort(inside);
    for (const fs::path & name : inside)
        if (!name.native().starts_with('$')) // the recycle bin and other folders of Windows
            static_cast<void>(addPhotos(sources, folder / name, true, stop, photos));
    return {};
}

bool isFitting(model::PhotoSource & source, const model::PhotoId & photo, const model::LookRequest & request)
{
    const auto info = withoutExceptions([&] { return source.readInfo(photo); });
    return info && std::ranges::contains(request.cameras, info->metadata.model) &&
        info->metadata.picture_style == request.picture_style;
}

/// Evenly from the first to the last one.
std::vector<model::PhotoId> spread(const std::vector<model::PhotoId> & photos, size_t count)
{
    std::vector<model::PhotoId> result;
    for (size_t i = 0; i < count; ++i)
        result.push_back(photos[i * photos.size() / count]);
    return result;
}
}

model::Result<ChosenPhotos> chooseLookPhotos(const LookSources & sources, const LookPhotos & wanted, const std::atomic<bool> & stop)
{
    std::vector<model::PhotoId> photos = wanted.photos;
    if (wanted.folder)
        if (const auto added = addPhotos(sources, *wanted.folder, wanted.with_subfolders, stop, photos); !added)
            return std::unexpected(added.error());

    ChosenPhotos chosen{photos.size()};
    chosen.request.cameras = sources.looks->cameraNames(wanted.camera);
    chosen.request.picture_style = wanted.picture_style;
    const auto start_looks = sources.looks->store()->list(wanted.camera);
    if (const auto * present = color::findStartProfile(start_looks, wanted.picture_style))
        chosen.request.present_look = sources.looks->find(present->id);
    if (photos.size() > model::LookRequest::MAX_PHOTOS)
        std::erase_if(photos, [&](const model::PhotoId & photo) { return !stop && !isFitting(*sources.source, photo, chosen.request); });
    if (stop)
        return std::unexpected(stopped());
    chosen.request.photos = spread(photos, std::min(photos.size(), model::LookRequest::MAX_PHOTOS));
    if (chosen.request.photos.empty())
        return std::unexpected(model::Error{model::ErrorCode::NotFound, "there are no raw photos of this camera in this style"});
    return chosen;
}
}
