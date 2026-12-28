#pragma once

#include <map>
#include <optional>
#include <span>
#include <unordered_map>
#include <RmlUi/Core/CallbackTexture.h>
#include "app/thumbnail_element.h"
#include "gpu/thumbnail_atlas.h"
#include "logic/thumbnail_loader.h"

namespace desktop
{
/// The thumbnails of one view, by the number of the photo, in the textures that all views share.
class ThumbnailStore
{
public:
    struct Slot
    {
        int version = 0;
        std::optional<gpu::ThumbnailAtlas::Place> place; /// empty when the photo cannot be shown
        model::Size size;
        std::optional<model::ErrorCode> problem; /// why there is no place
    };

    explicit ThumbnailStore(gpu::ThumbnailAtlas & atlas);
    ThumbnailStore(const ThumbnailStore &) = delete;
    ThumbnailStore & operator=(const ThumbnailStore &) = delete;

    /// Null when it was not loaded.
    const Slot * find(int photo) const;
    /// Replaces the old one. Empty when the photo cannot be shown.
    void put(int photo, int version, std::optional<Thumbnail> thumbnail);
    void put(const ThumbnailId & id, model::Result<Thumbnail> thumbnail);
    void keepOnly(std::span<const int> photos);
    void clear();
    /// The slot must have a place.
    void show(ThumbnailElement & element, const Slot & slot);
private:
    void release(const Slot & slot);

    gpu::ThumbnailAtlas & m_atlas;
    std::unordered_map<int, Slot> m_slots;
    std::map<int, Rml::CallbackTexture> m_textures;
};
}
