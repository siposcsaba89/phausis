#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <vector>
#include <model/image.h>
#include "gpu/device.h"
#include "gpu/picture_display.h"
#include "gpu/ui_renderer.h"

namespace desktop::gpu
{
/// The images of the window and the frames that draw into them. Throws Failure.
class Screen
{
public:
    static VkFormat chooseFormat(VkPhysicalDevice device, VkSurfaceKHR surface);

    Screen(Device & device, VkSurfaceKHR surface, VkFormat format, UiRenderer & renderer, PictureDisplay & pictures);
    ~Screen();

    /// Draws and shows one frame. False when the window has no area now, for example while it is minimised.
    bool draw(model::Size window, const std::function<void()> & paint);
    /// The window has another size.
    void resize();
    /// Without one nothing can be drawn. The old one must still exist.
    void setSurface(VkSurfaceKHR surface);
    /// Until the graphics chip has finished the last frame.
    void waitForFrame() const;
    model::Size size() const;

    /// Draws into an image of any size instead of the window.
    void drawToImage(model::Size size);
    void drawToWindow();
    /// Images keep sRGB, except for tests of the conversion.
    void convertImages(bool convert);
    bool isDrawingToImage() const;
    model::Image readImage() const;
private:
    struct Frame
    {
        OwnedCommandPool pool;
        VkCommandBuffer commands = nullptr;
        OwnedSemaphore acquired;
        uint64_t number = 0;
    };
    struct Target
    {
        VkImage image = nullptr;
        OwnedImageView view;
        OwnedFramebuffer framebuffer;
        OwnedSemaphore rendered;
    };

    bool createSwapchain(model::Size window);
    void createTargets(const std::vector<VkImage> & images, VkExtent2D size);
    void destroyTargets();
    bool acquire(const Frame & frame, model::Size window);
    void submit(Frame & frame, VkCommandBuffer uploads);
    void present();

    Device & m_device;
    VkSurfaceKHR m_surface;
    VkFormat m_format;
    UiRenderer & m_renderer;
    PictureDisplay & m_pictures;

    OwnedSwapchain m_swapchain;
    bool m_outdated = true;
    bool m_is_turned_later = false; /// by the system, which then calls each frame suboptimal
    VkExtent2D m_size{};
    Image m_samples;
    Image m_mask;
    Image m_image; /// instead of the window
    bool m_converts_images = false;
    std::vector<Target> m_targets;
    uint32_t m_target = 0;
    std::array<Frame, UiRenderer::FRAMES_IN_FLIGHT> m_frames;
    size_t m_frame = 0;
    uint64_t m_last_number = 0;
};
}
