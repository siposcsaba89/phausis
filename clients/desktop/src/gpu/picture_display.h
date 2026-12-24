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
/// Brings the newest picture of the photo into the user interface: from memory, as an image that the renderer has written,
/// or as a whole photo. Belongs to the main thread. Throws Failure.
class PictureDisplay
{
public:
    PictureDisplay(Device & device, UiRenderer & renderer);

    /// Copies 8-bit RGBA pixels.
    void show(const model::Image & picture);
    void show(std::shared_ptr<DisplayPicture> picture);
    void show(std::shared_ptr<PhotoTexture> photo);
    /// The same object for all pictures, without a set before the first one.
    const UiTexture & texture() const;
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

    void recordCopy(VkCommandBuffer commands, Copy & copy);

    void showPhoto(std::shared_ptr<PhotoTexture> photo);
    /// It ends when the chip has finished the frames that show it.
    void dropPhoto();

    Device & m_device;
    UiRenderer & m_renderer;
    UiTexture m_texture;
    std::array<Copy, COUNT> m_copies;
    std::array<DisplaySet, DisplayPictures::COUNT> m_display_sets;
    Copy * m_shown_copy = nullptr;
    Copy * m_next_copy = nullptr;
    std::shared_ptr<DisplayPicture> m_shown;
    std::shared_ptr<DisplayPicture> m_next;
    OwnedSampler m_sampler; /// for photos
    std::array<PhotoSet, COUNT> m_photo_sets;
    PhotoSet * m_shown_set = nullptr;
    std::shared_ptr<PhotoTexture> m_shown_photo;
    std::shared_ptr<PhotoTexture> m_next_photo;
};
}
