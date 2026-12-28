#include "app/thumbnail_store.h"

#include <algorithm>
#include <utility>
#include <RmlUi/Core/RenderManager.h>

namespace desktop
{
ThumbnailStore::ThumbnailStore(gpu::ThumbnailAtlas & atlas) : m_atlas(atlas)
{
}

const ThumbnailStore::Slot * ThumbnailStore::find(int photo) const
{
    const auto slot = m_slots.find(photo);
    return slot == m_slots.end() ? nullptr : &slot->second;
}

void ThumbnailStore::put(const ThumbnailId & id, model::Result<Thumbnail> thumbnail)
{
    if (thumbnail)
        return put(id.photo, id.version, std::move(*thumbnail));
    put(id.photo, id.version, std::nullopt);
    m_slots[id.photo].problem = thumbnail.error().code;
}

void ThumbnailStore::put(int photo, int version, std::optional<Thumbnail> thumbnail)
{
    Slot & slot = m_slots[photo];
    release(slot);
    slot = {.version = version};
    if (!thumbnail)
        return;
    slot.size = thumbnail->full.size;
    slot.place = m_atlas.add(std::move(thumbnail->full), std::move(thumbnail->half));
}

void ThumbnailStore::keepOnly(std::span<const int> photos)
{
    std::erase_if(m_slots, [&](const auto & entry) {
        if (std::ranges::contains(photos, entry.first))
            return false;
        release(entry.second);
        return true;
    });
}

void ThumbnailStore::clear()
{
    keepOnly({});
}

void ThumbnailStore::show(ThumbnailElement & element, const Slot & slot)
{
    const int page = slot.place->page;
    auto texture = m_textures.find(page);
    if (texture == m_textures.end())
        texture = m_textures.emplace(page, element.GetRenderManager()->MakeCallbackTexture(
            [&atlas = m_atlas, page](const Rml::CallbackTextureInterface & target) {
                target.SetTextureHandle(Rml::TextureHandle(&atlas.texture(page)), {1, 1});
                return true;
            })).first;
    element.show(texture->second, m_atlas.area(*slot.place, slot.size), slot.size);
}

void ThumbnailStore::release(const Slot & slot)
{
    if (slot.place)
        m_atlas.remove(*slot.place);
}
}
