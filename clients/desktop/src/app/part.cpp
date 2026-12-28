#include "app/part.h"

#include "logic/editor.h"
#include "logic/gallery.h"
#include "logic/key_texts.h"
#include "system/file_browser.h"

namespace desktop
{
namespace
{
Shared::Photos idsOf(const Gallery & gallery, const std::vector<int> & photos)
{
    Shared::Photos ids;
    for (const int photo : photos)
        ids.push_back({gallery.photos()[size_t(photo)].stamp.path});
    return ids;
}
}

Shared::Photos Shared::chosenPhotos() const
{
    if (!is_in_gallery() || is_large())
        return currentPhoto();
    return idsOf(gallery, gallery.selection());
}

Shared::Photos Shared::chosenWithGroups() const
{
    if (!is_in_gallery() || is_large())
        return currentPhoto();
    return idsOf(gallery, gallery.selectionWithGroups());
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

std::string Shared::keyOf(Action action) const
{
    return textOf(keys.keysOf(action));
}

void Shared::showInExplorer(const std::filesystem::path & path, bool is_folder) const
{
    if (!system::hasFileBrowser())
        return;
    workspace.services().workers->run(core::WorkKind::Load, [path, is_folder] {
        is_folder ? system::showFolder(path) : system::showFile(path);
    });
}
}
