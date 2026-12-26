#pragma once

#include <memory>
#include <model/image.h>
#include <model/render.h>
#include <napalm/vulkan/device.h>

namespace render
{
/// An RGBA8 image of the window. It was created for the queue families of the window and of the kernels, with the usage
/// STORAGE. When the renderer hands it over, the kernels have finished and the layout is SHADER_READ_ONLY_OPTIMAL.
class WindowImage : public model::DisplayImage
{
public:
    virtual VkImage image() const = 0;
    virtual VkImageView view() const = 0;
};

/// The part of the window that the renderer needs. It must live until the renderer has been destroyed.
class Display
{
public:
    virtual ~Display() = default;

    virtual const napalm::vulkan::SharedDevice & device() const = 0;
    /// Called on the render thread. Can wait until the window has given an image back. Returns null when the window
    /// closes. Throws a std::exception.
    virtual std::shared_ptr<WindowImage> take(model::Size size) = 0;
};
}
