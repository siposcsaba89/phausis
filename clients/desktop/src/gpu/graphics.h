#pragma once

#include <functional>
#include <memory>
#include <string>
#include <variant>
#include <model/error.h>
#include <model/image.h>
#include "gpu/device.h"
#include "gpu/picture_display.h"
#include "gpu/screen.h"
#include "gpu/thumbnail_atlas.h"

struct SDL_Window;

namespace desktop::gpu
{
struct GraphicsOptions
{
    bool validation = false;
};

using Picture = std::variant<model::Image, std::shared_ptr<DisplayPicture>, std::shared_ptr<PhotoTexture>>;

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
    /// Clipped pixels of the picture get a colour.
    void markClipping(bool mark);

    Instance & instance();
    Device & device();
    UiRenderer & renderer();
    Screen & screen();
    const UiTexture & picture() const;
    ThumbnailAtlas & thumbnails();
    /// For the renderer. Null when the chip of the window cannot run the kernels.
    const std::shared_ptr<DisplayPictures> & display() const;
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
    std::shared_ptr<DisplayPictures> m_display;
    PictureDisplay m_pictures;
    ThumbnailAtlas m_thumbnails;
    Screen m_screen;
};
}
