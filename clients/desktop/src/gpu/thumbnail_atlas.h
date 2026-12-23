#pragma once

#include <deque>
#include <optional>
#include <vector>
#include <model/image.h>
#include "gpu/device.h"
#include "gpu/ui_renderer.h"

namespace desktop::gpu
{
/// Many small pictures in a few large textures. Each has a second version in half the size, so it can be drawn small.
class ThumbnailAtlas
{
public:
    static constexpr int LARGEST_SIDE = 320;

    struct Place
    {
        int page = 0;
        int slot = 0;

        bool operator==(const Place &) const = default;
    };

    ThumbnailAtlas(Device & device, UiRenderer & renderer);

    /// The pictures have three colours. They are copied with the next upload().
    Place add(model::Image full, model::Image half);
    /// Another picture can take the place at once.
    void remove(Place place);
    /// The texture stays the same object.
    const UiTexture & texture(int page) const;
    /// The part of the texture with a picture of this size.
    model::Rect area(Place place, model::Size size) const;
    /// Called before a frame. Throws Failure.
    void upload();
private:
    struct Page
    {
        Image image;
        UiTexture texture;
        std::vector<bool> used;
        bool ready = false; /// false until the image has its layout
    };
    struct Waiting
    {
        Place place;
        model::Image full;
        model::Image half;
    };

    void prepare(Page & page);

    Device & m_device;
    UiRenderer & m_renderer;
    OwnedSampler m_sampler;
    std::deque<Page> m_pages;
    std::vector<Waiting> m_waiting;
};
}
