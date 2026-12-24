#include "app/part.h"

#include "logic/editor.h"
#include "logic/gallery.h"
#include "system/file_browser.h"

namespace desktop
{
Shared::Photos Shared::chosenPhotos() const
{
    if (!is_in_gallery())
        return currentPhoto();
    Photos photos;
    for (const int photo : gallery.selection())
        photos.push_back({gallery.photos()[size_t(photo)].stamp.path});
    return photos;
}

Shared::Photos Shared::currentPhoto() const
{
    if (is_in_gallery())
    {
        const int photo = gallery.current();
        return gallery.positionOf(photo) < 0 ? Photos() : Photos{{gallery.photos()[size_t(photo)].stamp.path}};
    }
    const core::Document * document = editor.document();
    return document && editor.opening().empty() ? Photos{document->photo()} : Photos();
}

void Shared::showInExplorer(const std::filesystem::path & path, bool is_folder) const
{
    workspace.services().workers->run(core::WorkKind::Load, [path, is_folder] {
        is_folder ? system::showFolder(path) : system::showFile(path);
    });
}
}
