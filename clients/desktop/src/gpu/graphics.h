#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>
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
    std::string chip; /// see chooseDevice()
    bool saves_energy = false;
    bool shares_pictures = true; /// false is for tests: as if the chip of the window could not run the kernels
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

    /// See Screen::draw(). Also false when the window has just lost its surface. The next call opens it again.
    model::Result<bool> draw(model::Size window, const std::function<void()> & paint);
    /// Before the system takes the surface of the window away.
    void leaveWindow();
    model::Result<void> show(Picture picture, PictureSide side = PictureSide::Edited);
    /// Gives back its memory.
    model::Result<void> hide(PictureSide side);
    /// Clipped pixels of the picture get a colour.
    void markClipping(bool mark);
    /// See UiRenderer::convertColours(). For all that is drawn into the window.
    model::Result<void> convertColours(const std::optional<ColourMatrix> & matrix);

    Instance & instance();
    Device & device();
    /// The chips that the user can choose for the next start.
    std::vector<DeviceInfo> choices() const;
    UiRenderer & renderer();
    Screen & screen();
    const UiTexture & picture(PictureSide side = PictureSide::Edited) const;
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

    void openWindow();

    SDL_Window * m_window;
    Instance m_instance;
    std::optional<Surface> m_surface;
    Device m_device;
    VkFormat m_format;
    UiRenderer m_renderer;
    std::shared_ptr<DisplayPictures> m_display;
    PictureDisplay m_pictures;
    ThumbnailAtlas m_thumbnails;
    Screen m_screen;
};
}
