#pragma once

#include <memory>
#include <vector>
#include <render/display.h>

namespace measure
{
class Device;

/// Gives the renderer images as the window does, but nothing shows them.
class WindowImages : public render::Display
{
public:
    WindowImages();
    ~WindowImages() override;

    const napalm::vulkan::SharedDevice & device() const override;
    std::shared_ptr<render::WindowImage> take(model::Size size) override;
private:
    std::shared_ptr<Device> m_device;
    std::vector<std::shared_ptr<render::WindowImage>> m_images;
};
}
