#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <model/error.h>
#include <model/image.h>
#include "gpu/device.h"
#include "gpu/picture_display.h"
#include "gpu/screen.h"

struct SDL_Window;

namespace desktop::gpu
{
struct GraphicsOptions
{
    std::optional<DeviceUuid> renderer; /// the chip the picture is calculated on
    bool validation = false;
};

using Picture = std::variant<model::Image, std::shared_ptr<SharedPicture>>;

/// Everything Vulkan does for one window. The errors have the code GpuFailure.
class Graphics
{
public:
    static model::Result<std::unique_ptr<Graphics>> create(SDL_Window * window, const GraphicsOptions & options);
    ~Graphics();
    Graphics(const Graphics &) = delete;
    Graphics & operator=(const Graphics &) = delete;

    /// See Screen::draw().
    model::Result<bool> draw(model::Size window, const std::function<void()> & paint);
    model::Result<void> show(Picture picture);

    Instance & instance();
    Device & device();
    UiRenderer & renderer();
    Screen & screen();
    const UiTexture & picture() const;
    /// Null when this computer cannot share images.
    const std::shared_ptr<SharedPictures> & sharedPictures() const;
private:
    class Surface
    {
    public:
        Surface(VkInstance instance, SDL_Window * window);
        ~Surface();
        operator VkSurfaceKHR() const { return m_surface; }
    private:
        VkInstance m_instance;
        VkSurfaceKHR m_surface = nullptr;
    };

    Graphics(SDL_Window * window, const GraphicsOptions & options);

    Instance m_instance;
    Surface m_surface;
    Device m_device;
    VkFormat m_format;
    UiRenderer m_renderer;
    std::shared_ptr<SharedPictures> m_shared;
    PictureDisplay m_pictures;
    Screen m_screen;
};
}
