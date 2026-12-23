#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>
#include <model/image.h>
#include "gpu/shared_pictures.h"
#include "gpu/ui_renderer.h"

namespace desktop::gpu
{
/// Brings the newest picture of the photo into the user interface, either from memory or as a shared image. Belongs to
/// the main thread. Throws Failure.
class PictureDisplay
{
public:
    PictureDisplay(Device & device, UiRenderer & renderer);

    /// Copies 8-bit RGBA pixels.
    void show(const model::Image & picture);
    void show(std::shared_ptr<SharedPicture> picture);
    /// The same object for all pictures, without a set before the first one.
    const UiTexture & texture() const;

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
    struct Shared
    {
        VkDescriptorSet set = nullptr;
        uint64_t generation = 0;
    };

    void recordCopy(VkCommandBuffer commands, Copy & copy);
    void leaveShared(VkCommandBuffer commands);

    Device & m_device;
    UiRenderer & m_renderer;
    UiTexture m_texture;
    std::array<Copy, COUNT> m_copies;
    std::array<Shared, SharedPictures::COUNT> m_shared;
    Copy * m_shown_copy = nullptr;
    Copy * m_next_copy = nullptr;
    std::shared_ptr<SharedPicture> m_shown_shared;
    std::shared_ptr<SharedPicture> m_next_shared;
    std::shared_ptr<SharedPicture> m_leaving;
};
}
