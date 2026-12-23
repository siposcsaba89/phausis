#include "gpu/graphics.h"

namespace desktop::gpu
{
namespace
{
DeviceInfo chooseFor(const Instance & instance, VkSurfaceKHR surface, const std::optional<DeviceUuid> & renderer)
{
    const std::vector<DeviceInfo> devices = instance.devices(surface);
    const DeviceInfo * chosen = chooseDevice(devices, renderer);
    if (!chosen)
        throw Failure("no graphics chip supports Vulkan 1.2 for this window");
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
    m_instance(system::surfaceExtensions(window), options.validation),
    m_surface(m_instance, window),
    m_device(m_instance, chooseFor(m_instance, m_surface, options.renderer)),
    m_format(Screen::chooseFormat(m_device.info().handle, m_surface)),
    m_renderer(m_device, m_format),
    m_shared(SharedPictures::isPossible(m_device) ? std::make_shared<SharedPictures>(m_device) : nullptr),
    m_pictures(m_device, m_renderer),
    m_screen(m_device, m_surface, m_format, m_renderer, m_pictures)
{
}

Graphics::~Graphics()
{
    m_device.waitForAll();
}

model::Result<bool> Graphics::draw(model::Size window, const std::function<void()> & paint)
{
    return withoutExceptions([&] { return m_screen.draw(window, paint); });
}

model::Result<void> Graphics::show(Picture picture)
{
    return withoutExceptions([&] {
        std::visit([this](auto && content) { m_pictures.show(std::move(content)); }, std::move(picture));
    });
}

Instance & Graphics::instance()
{
    return m_instance;
}

Device & Graphics::device()
{
    return m_device;
}

UiRenderer & Graphics::renderer()
{
    return m_renderer;
}

Screen & Graphics::screen()
{
    return m_screen;
}

const UiTexture & Graphics::picture() const
{
    return m_pictures.texture();
}

const std::shared_ptr<SharedPictures> & Graphics::sharedPictures() const
{
    return m_shared;
}
}
