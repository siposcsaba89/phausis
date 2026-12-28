#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>
#include <model/image.h>
#include "gpu/display_pictures.h"
#include "gpu/photo_texture.h"
#include "gpu/ui_renderer.h"

namespace desktop::gpu
{
/// The photo has a second picture only while it is compared side by side.
enum class PictureSide
{
    Edited,
    Before,
    Map, /// the small whole photo
    DialogUpper,
    DialogLower,
    Large, /// the whole photo in the large view of the gallery
    LargeDetail, /// the visible part of it while it is zoomed in
    BesideLeft, /// the same for photos next to each other
    BesideLeftDetail,
    BesideRight,
    BesideRightDetail,
    Count
};

/// Brings the newest picture of each side into the user interface: from memory, as an image that the renderer has written,
/// or as a whole photo. Belongs to the main thread. Throws Failure.
class PictureDisplay
{
public:
    PictureDisplay(Device & device, UiRenderer & renderer);

    /// Copies 8-bit RGBA pixels.
    void show(const model::Image & picture, PictureSide side);
    void show(std::shared_ptr<DisplayPicture> picture, PictureSide side);
    void show(std::shared_ptr<PhotoTexture> photo, PictureSide side);
    /// Gives its memory back.
    void hide(PictureSide side);
    /// The same object for all pictures of the side, without a set before the first one.
    const UiTexture & texture(PictureSide side) const;
    /// Not in a dialog.
    void markClipping(bool mark);

    /// Before the render pass that draws the picture.
    void record(VkCommandBuffer commands);
    void frameSubmitted(uint64_t number);
private:
    static constexpr int COUNT = UiRenderer::FRAMES_IN_FLIGHT + 1;

    struct Copy
    {
        model::Size size;
        Image image;
        Buffer staging;
        VkDescriptorSet set = nullptr;
        uint64_t last_use = 0;
    };
    struct DisplaySet
    {
        VkDescriptorSet set = nullptr;
        uint64_t generation = 0;
    };

    struct PhotoSet
    {
        VkDescriptorSet set = nullptr;
        uint64_t last_use = 0;
    };

    struct Side
    {
        UiTexture texture;
        std::array<Copy, COUNT> copies;
        Copy * shown_copy = nullptr;
        Copy * next_copy = nullptr;
        std::shared_ptr<DisplayPicture> shown;
        std::shared_ptr<DisplayPicture> next;
        PhotoSet * shown_set = nullptr;
        std::shared_ptr<PhotoTexture> shown_photo;
        std::shared_ptr<PhotoTexture> next_photo;
    };

    Side & sideOf(PictureSide side);
    void record(VkCommandBuffer commands, Side & side);
    void recordCopy(VkCommandBuffer commands, Copy & copy);

    void showPhoto(Side & side, std::shared_ptr<PhotoTexture> photo);
    /// It ends when the chip has finished the frames that show it.
    void dropPhoto(Side & side);

    Device & m_device;
    UiRenderer & m_renderer;
    std::array<Side, size_t(PictureSide::Count)> m_sides;
    std::array<DisplaySet, DisplayPictures::COUNT> m_display_sets;
    OwnedSampler m_sampler; /// for photos
    std::array<PhotoSet, UiRenderer::FRAMES_IN_FLIGHT + size_t(PictureSide::Count)> m_photo_sets;
};
}
