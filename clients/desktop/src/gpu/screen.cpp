#include "gpu/screen.h"

#include <algorithm>
#include "system/system.h"

namespace desktop::gpu
{
namespace
{
constexpr uint64_t LONGEST_WAIT = 1'000'000'000;
constexpr int ATTEMPTS = 4;
constexpr uint32_t IMAGES = 3;

VkCompositeAlphaFlagBitsKHR opaque(const VkSurfaceCapabilitiesKHR & can)
{
    return can.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR :
        VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
}
}

VkFormat Screen::chooseFormat(VkPhysicalDevice device, VkSurfaceKHR surface)
{
    uint32_t count = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(device, surface, &count, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(count);
    vkGetPhysicalDeviceSurfaceFormatsKHR(device, surface, &count, formats.data());
    for (const VkFormat format : {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM})
        if (std::ranges::any_of(formats, [&](const VkSurfaceFormatKHR & f) {
                return f.format == format && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
            }))
            return format;
    throw Failure("the window has no usable colour format");
}

Screen::Screen(Device & device, VkSurfaceKHR surface, VkFormat format, UiRenderer & renderer,
    PictureDisplay & pictures) :
    m_device(device), m_surface(surface), m_format(format), m_renderer(renderer), m_pictures(pictures)
{
    for (Frame & frame : m_frames)
    {
        const VkCommandPoolCreateInfo pool{.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
            .flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT,
            .queueFamilyIndex = m_device.info().family};
        frame.pool = create<OwnedCommandPool>(m_device, vkCreateCommandPool, pool, "creating commands");
        const VkCommandBufferAllocateInfo buffer{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
            .commandPool = frame.pool,
            .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
            .commandBufferCount = 1};
        check(vkAllocateCommandBuffers(m_device, &buffer, &frame.commands), "creating commands");
        const VkSemaphoreCreateInfo semaphore{.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        frame.acquired = create<OwnedSemaphore>(m_device, vkCreateSemaphore, semaphore, "creating a semaphore");
    }
}

Screen::~Screen()
{
    m_device.waitForAll();
}

void Screen::resize()
{
    m_outdated = true;
}

void Screen::setSurface(VkSurfaceKHR surface)
{
    m_device.waitForAll();
    if (!isDrawingToImage())
        destroyTargets();
    m_swapchain = {};
    m_surface = surface;
    m_outdated = true;
}

void Screen::waitForFrame() const
{
    m_device.wait(m_last_number);
}

model::Size Screen::size() const
{
    return {int32_t(m_size.width), int32_t(m_size.height)};
}

void Screen::destroyTargets()
{
    m_targets.clear();
    m_samples = {};
    m_mask = {};
}

void Screen::createTargets(const std::vector<VkImage> & images, VkExtent2D size)
{
    m_size = size;
    m_samples = Image(m_device, m_device.allocator(), imageInfo(m_format, size,
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT, m_renderer.samples()));
    const VkImageAspectFlags depth =
        m_renderer.stencilFormat() == VK_FORMAT_S8_UINT ? 0 : VK_IMAGE_ASPECT_DEPTH_BIT;
    m_mask = Image(m_device, m_device.allocator(), imageInfo(m_renderer.stencilFormat(), size,
        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT, m_renderer.samples()),
        VK_IMAGE_ASPECT_STENCIL_BIT | depth);
    for (const VkImage image : images)
    {
        Target target;
        target.image = image;
        target.view = create<OwnedImageView>(m_device, vkCreateImageView, viewInfo(image, m_format),
            "creating an image view");
        const VkImageView views[] = {m_samples.view(), m_mask.view(), target.view};
        const VkFramebufferCreateInfo framebuffer{.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
            .renderPass = m_renderer.renderPass(),
            .attachmentCount = 3,
            .pAttachments = views,
            .width = size.width,
            .height = size.height,
            .layers = 1};
        target.framebuffer = create<OwnedFramebuffer>(m_device, vkCreateFramebuffer, framebuffer,
            "creating a framebuffer");
        const VkSemaphoreCreateInfo semaphore{.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        target.rendered = create<OwnedSemaphore>(m_device, vkCreateSemaphore, semaphore, "creating a semaphore");
        m_targets.push_back(std::move(target));
    }
}

bool Screen::createSwapchain(model::Size window)
{
    const VkPhysicalDevice physical = m_device.info().handle;
    VkSurfaceCapabilitiesKHR can;
    check(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical, m_surface, &can), "asking for the size of the window");
    // Not the current size, which is still the old one on Android when the device was turned.
    const VkExtent2D size{std::clamp(uint32_t(window.width), can.minImageExtent.width, can.maxImageExtent.width),
        std::clamp(uint32_t(window.height), can.minImageExtent.height, can.maxImageExtent.height)};
    if (size.width == 0 || size.height == 0)
        return false;

    uint32_t count = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(physical, m_surface, &count, nullptr);
    std::vector<VkPresentModeKHR> modes(count);
    vkGetPhysicalDeviceSurfacePresentModesKHR(physical, m_surface, &count, modes.data());
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
    if (system::PACES_FRAMES)
        for (const VkPresentModeKHR fast : {VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_MAILBOX_KHR})
            if (std::ranges::contains(modes, fast))
                mode = fast;

    const VkSurfaceTransformFlagBitsKHR transform = can.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR ?
        VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : can.currentTransform;
    m_is_turned_later = transform != can.currentTransform;

    m_device.waitForAll();
    destroyTargets();
    const OwnedSwapchain old = std::move(m_swapchain);
    const VkSwapchainCreateInfoKHR info{.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
        .surface = m_surface,
        .minImageCount = std::min(std::max(can.minImageCount, IMAGES),
            can.maxImageCount ? can.maxImageCount : UINT32_MAX),
        .imageFormat = m_format,
        .imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR,
        .imageExtent = size,
        .imageArrayLayers = 1,
        .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
        .preTransform = transform,
        .compositeAlpha = opaque(can),
        .presentMode = mode,
        .clipped = VK_TRUE,
        .oldSwapchain = old};
    m_swapchain = create<OwnedSwapchain>(m_device, vkCreateSwapchainKHR, info, "preparing the window for drawing");
    check(vkGetSwapchainImagesKHR(m_device, m_swapchain, &count, nullptr), "preparing the window for drawing");
    std::vector<VkImage> images(count);
    check(vkGetSwapchainImagesKHR(m_device, m_swapchain, &count, images.data()), "preparing the window for drawing");
    createTargets(images, size);
    m_outdated = false;
    return true;
}

bool Screen::acquire(const Frame & frame, model::Size window)
{
    if (isDrawingToImage())
    {
        m_target = 0;
        return true;
    }
    for (int attempt = 0; attempt < ATTEMPTS; ++attempt)
    {
        if ((m_outdated || !m_swapchain) && !createSwapchain(window))
            return false;
        const VkResult result = vkAcquireNextImageKHR(m_device, m_swapchain, LONGEST_WAIT, frame.acquired, nullptr,
            &m_target);
        if (result == VK_SUCCESS)
            return true;
        m_outdated = result != VK_SUBOPTIMAL_KHR || !m_is_turned_later;
        if (result == VK_SUBOPTIMAL_KHR)
            return true;
        if (result != VK_ERROR_OUT_OF_DATE_KHR && result != VK_TIMEOUT && result != VK_NOT_READY)
            check(result, "drawing in the window");
    }
    return false;
}

bool Screen::draw(model::Size window, const std::function<void()> & paint)
{
    Frame & frame = m_frames[m_frame];
    m_device.wait(frame.number);
    if (!acquire(frame, window))
        return false;

    check(vkResetCommandPool(m_device, frame.pool, 0), "recording commands");
    const VkCommandBufferBeginInfo begin{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    check(vkBeginCommandBuffer(frame.commands, &begin), "recording commands");
    m_pictures.record(frame.commands);

    VkClearValue clear[2] = {};
    clear[0].color.float32[3] = 1.0f;
    const VkRenderPassBeginInfo pass{.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
        .renderPass = m_renderer.renderPass(),
        .framebuffer = m_targets[m_target].framebuffer,
        .renderArea = {{0, 0}, m_size},
        .clearValueCount = 2,
        .pClearValues = clear};
    vkCmdBeginRenderPass(frame.commands, &pass, VK_SUBPASS_CONTENTS_INLINE);
    m_renderer.beginFrame(frame.commands, m_size, !isDrawingToImage() || m_converts_images);
    paint();
    const VkCommandBuffer uploads = m_renderer.endFrame();
    vkCmdEndRenderPass(frame.commands);

    const bool to_image = isDrawingToImage();
    imageBarrier(frame.commands, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
        to_image ? VK_PIPELINE_STAGE_TRANSFER_BIT : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
        imageBarrier(m_targets[m_target].image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            to_image ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
            VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, to_image ? VK_ACCESS_TRANSFER_READ_BIT : VkAccessFlags(0)));
    check(vkEndCommandBuffer(frame.commands), "recording commands");
    submit(frame, uploads);
    if (!to_image)
        present();
    m_renderer.throwFailure();
    return true;
}

void Screen::submit(Frame & frame, VkCommandBuffer uploads)
{
    std::vector<VkCommandBuffer> buffers;
    if (uploads)
        buffers.push_back(uploads);
    buffers.push_back(frame.commands);
    const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    const uint32_t semaphores = isDrawingToImage() ? 0 : 1;
    frame.number = m_device.submit({.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .waitSemaphoreCount = semaphores,
        .pWaitSemaphores = frame.acquired.address(),
        .pWaitDstStageMask = &stage,
        .commandBufferCount = uint32_t(buffers.size()),
        .pCommandBuffers = buffers.data(),
        .signalSemaphoreCount = semaphores,
        .pSignalSemaphores = m_targets[m_target].rendered.address()});
    m_last_number = frame.number;
    m_renderer.frameSubmitted(frame.number);
    m_pictures.frameSubmitted(frame.number);
    m_frame = (m_frame + 1) % m_frames.size();
}

void Screen::present()
{
    const VkPresentInfoKHR info{.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = m_targets[m_target].rendered.address(),
        .swapchainCount = 1,
        .pSwapchains = m_swapchain.address(),
        .pImageIndices = &m_target};
    const VkResult result = m_device.present(info);
    if (result == VK_ERROR_OUT_OF_DATE_KHR || (result == VK_SUBOPTIMAL_KHR && !m_is_turned_later))
        m_outdated = true;
    else if (result != VK_SUBOPTIMAL_KHR)
        check(result, "showing the window");
    system::waitForCompositor();
}

void Screen::drawToImage(model::Size size)
{
    m_device.waitForAll();
    destroyTargets();
    const VkExtent2D extent{uint32_t(size.width), uint32_t(size.height)};
    m_image = Image(m_device, m_device.allocator(), imageInfo(m_format, extent,
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT));
    createTargets({m_image}, extent);
}

void Screen::drawToWindow()
{
    m_device.waitForAll();
    destroyTargets();
    m_image = {};
    m_outdated = true;
}

void Screen::convertImages(bool convert)
{
    m_converts_images = convert;
}

bool Screen::isDrawingToImage() const
{
    return VkImage(m_image) != nullptr;
}

model::Image Screen::readImage() const
{
    if (!isDrawingToImage())
        throw Failure("only an image can be read");
    model::Image result{size(), model::OutputFormat::Rgba8, {}};
    result.pixels.resize(size_t(m_size.width) * m_size.height * 4);
    const Buffer buffer(m_device.allocator(), result.pixels.size(), VK_BUFFER_USAGE_TRANSFER_DST_BIT, HostAccess::Read);
    m_device.run([&](VkCommandBuffer commands) {
        const VkBufferImageCopy copy{.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
            .imageExtent = {m_size.width, m_size.height, 1}};
        vkCmdCopyImageToBuffer(commands, m_image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &copy);
        const VkMemoryBarrier host{.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
        vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0,
            nullptr, 0, nullptr);
    });
    buffer.invalidate();
    std::copy_n(buffer.data(), result.pixels.size(), result.pixels.begin());
    if (m_format == VK_FORMAT_B8G8R8A8_UNORM)
        for (size_t i = 0; i < result.pixels.size(); i += 4)
            std::swap(result.pixels[i], result.pixels[i + 2]);
    return result;
}
}
