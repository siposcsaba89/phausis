#include "look_photos.h"

#include <algorithm>
#include "core/edit_files.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
const size_t MIN_SCENES = model::LookRequest::MIN_SCENES;

model::Result<void> addPhotos(FileSystem & disk, const fs::path & folder, bool with_subfolders, const std::atomic<bool> & stop,
    std::vector<model::PhotoId> & photos)
{
    auto names = disk.fileNames(folder);
    if (!names)
        return std::unexpected(names.error());
    std::ranges::sort(*names);
    for (const fs::path & name : *names)
        if (isPhotoName(name))
            photos.push_back({folder / name});
    if (!with_subfolders)
        return {};
    auto inside = disk.subfolders(folder).value_or(std::vector<Subfolder>());
    std::ranges::sort(inside, {}, &Subfolder::name);
    for (const Subfolder & subfolder : inside)
        if (!stop && !subfolder.is_hidden && !subfolder.is_link)
            static_cast<void>(addPhotos(disk, folder / subfolder.name, true, stop, photos));
    return {};
}
}

model::Result<std::vector<model::PhotoId>> findLookPhotos(FileSystem & disk, const LookPhotos & wanted, const std::atomic<bool> & stop)
{
    std::vector<model::PhotoId> photos = wanted.photos;
    if (wanted.folder)
        if (const auto added = addPhotos(disk, *wanted.folder, wanted.with_subfolders, stop, photos); !added)
            return std::unexpected(added.error());
    if (stop)
        return std::unexpected(model::Error{model::ErrorCode::Cancelled, "the search for photos was stopped"});
    return photos;
}

const model::LookGroup * chooseGroup(const model::LookSurvey & survey, const LookWish & wish)
{
    const auto fits = [&](const model::LookGroup & group) {
        return (!wish.camera || std::ranges::contains(group.cameras, *wish.camera)) &&
            (!wish.picture_style || group.picture_style.value_or(std::string(UNKNOWN_STYLE)) == *wish.picture_style);
    };
    if (survey.suggested && fits(survey.groups[*survey.suggested]))
        return &survey.groups[*survey.suggested];
    const model::LookGroup * best = nullptr;
    for (const model::LookGroup & group : survey.groups)
        if (fits(group) && (!best || (best->chosen.size() < MIN_SCENES && group.chosen.size() >= MIN_SCENES)))
            best = &group;
    return best;
}
}
