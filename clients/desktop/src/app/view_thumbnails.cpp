#include <app/view_thumbnails.h>

#include <algorithm>
#include <iterator>
#include <limits>
#include <utility>

namespace desktop
{
ViewThumbnails::ViewThumbnails(Gallery & gallery, Ui & ui, gpu::ThumbnailAtlas & atlas) : m_gallery(gallery), m_ui(ui), m_store(atlas)
{
}

ViewThumbnails::~ViewThumbnails()
{
    m_store.clear();
}

ThumbnailStore * ViewThumbnails::storeOf(int photo, bool with_old) const
{
    const int version = m_gallery.photos()[size_t(photo)].version;
    ThumbnailStore & grid = m_ui.gallery().thumbnails();
    for (ThumbnailStore * store : {&m_store, &grid})
        if (const ThumbnailStore::Slot * slot = store->find(photo); slot && slot->version == version)
            return store;
    if (with_old)
        for (ThumbnailStore * store : {&m_store, &grid})
            if (store->find(photo))
                return store;
    return nullptr;
}

void ViewThumbnails::want(std::vector<int> photos)
{
    m_wanted = std::move(photos);
    m_store.keepOnly(m_wanted);
    std::vector<int> missing;
    std::ranges::copy_if(m_wanted, std::back_inserter(missing), [this](int photo) { return !storeOf(photo); });
    m_gallery.want(std::move(missing));
}

std::vector<int> ViewThumbnails::take()
{
    std::vector<int> photos;
    if (!m_gallery.hasThumbnails())
        return photos;
    for (ThumbnailResult & result : m_gallery.takeThumbnails(std::numeric_limits<size_t>::max()))
    {
        if (!std::ranges::contains(m_wanted, result.id.photo))
            continue;
        m_store.put(result.id.photo, result.id.version, result.thumbnail ? std::optional(std::move(*result.thumbnail)) : std::nullopt);
        photos.push_back(result.id.photo);
    }
    return photos;
}

void ViewThumbnails::clear()
{
    m_wanted.clear();
    m_store.clear();
    m_gallery.want({});
}
}
