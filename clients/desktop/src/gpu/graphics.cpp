#include "gpu/graphics.h"

#include "gpu/device_notes.h"
#include "system/system.h"

namespace desktop::gpu
{
namespace
{
DeviceInfo chooseFor(const Instance & instance, VkSurfaceKHR surface, const GraphicsOptions & options)
{
    const std::vector<DeviceInfo> devices = instance.devices(surface);
    const DeviceInfo * chosen = chooseDevice(devices, options.chip, options.saves_energy);
    noteDevices(devices, chosen);
    if (!chosen)
        throw Failure("no graphics chip supports Vulkan 1.2, or 1.1 with timeline semaphores, for this window");
    return *chosen;
}

template <typename Function>
auto withoutExceptions(Function function) -> model::Result<decltype(function())>
{
    try
    {
        if constexpr (std::is_void_v<decltype(function())>)
        {
            function();
            return {};
        }
        else
            return function();
    }
    catch (const std::exception & error)
    {
        return std::unexpected(model::Error{model::ErrorCode::GpuFailure, error.what()});
    }
}
}

Graphics::Surface::Surface(VkInstance instance, SDL_Window * window) :
    m_instance(instance)
{
    check(system::createSurface(instance, window, m_surface), "opening the window for drawing");
}

Graphics::Surface::~Surface()
{
    vkDestroySurfaceKHR(m_instance, m_surface, nullptr);
}

model::Result<std::unique_ptr<Graphics>> Graphics::create(SDL_Window * window, const GraphicsOptions & options)
{
    return withoutExceptions([&] { return std::unique_ptr<Graphics>(new Graphics(window, options)); });
}

Graphics::Graphics(SDL_Window * window, const GraphicsOptions & options) :
    m_window(window),
    m_instance(system::surfaceExtensions(window), options.validation),
    m_surface(std::in_place, m_instance, window),
    m_device(m_instance, chooseFor(m_instance, *m_surface, options)),
    m_format(Screen::chooseFormat(m_device.info().handle, *m_surface)),
    m_renderer(m_device, m_format),
    m_display(m_device.info().runs_kernels && options.shares_pictures ? std::make_shared<DisplayPictures>(m_device) : nullptr),
    m_pictures(m_device, m_renderer),
    m_thumbnails(m_device, m_renderer),
    m_screen(m_device, *m_surface, m_format, m_renderer, m_pictures)
{
    if (!m_display)
        m_instance.shareFunctionsWithKernels();
}

Graphics::~Graphics()
{
    m_device.waitForAll();
}

model::Result<bool> Graphics::draw(model::Size window, const std::function<void()> & paint)
{
    return withoutExceptions([&] {
        try
        {
            if (!m_surface)
                openWindow();
            m_thumbnails.upload();
            return m_screen.draw(window, paint);
        }
        catch (const SurfaceLost &)
        {
            leaveWindow();
            return false;
        }
    });
}

void Graphics::openWindow()
{
    m_surface.emplace(m_instance, m_window);
    m_screen.setSurface(*m_surface);
}

void Graphics::leaveWindow()
{
    m_screen.setSurface(nullptr);
    m_surface.reset();
}

model::Result<void> Graphics::show(Picture picture, PictureSide side)
{
    return withoutExceptions([&] {
        std::visit([&](auto && content) { m_pictures.show(std::move(content), side); }, std::move(picture));
    });
}

model::Result<void> Graphics::hide(PictureSide side)
{
    return withoutExceptions([&] {
        m_pictures.hide(side);
        if (m_display)
            m_display->trim();
    });
}

void Graphics::markClipping(bool mark)
{
    m_pictures.markClipping(mark);
}

model::Result<void> Graphics::convertColours(const std::optional<ColourMatrix> & matrix)
{
    return withoutExceptions([&] { m_renderer.convertColours(matrix); });
}

Instance & Graphics::instance()
{
    return m_instance;
}

Device & Graphics::device()
{
    return m_device;
}

std::vector<DeviceInfo> Graphics::choices() const
{
    return m_surface ? choicesOf(m_instance.devices(*m_surface)) : std::vector<DeviceInfo>();
}

UiRenderer & Graphics::renderer()
{
    return m_renderer;
}

Screen & Graphics::screen()
{
    return m_screen;
}

const UiTexture & Graphics::picture(PictureSide side) const
{
    return m_pictures.texture(side);
}

ThumbnailAtlas & Graphics::thumbnails()
{
    return m_thumbnails;
}

const std::shared_ptr<DisplayPictures> & Graphics::display() const
{
    return m_display;
}
}
