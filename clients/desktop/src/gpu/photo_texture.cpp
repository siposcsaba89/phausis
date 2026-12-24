#include "gpu/photo_texture.h"

#include <algorithm>
#include <bit>

namespace desktop::gpu
{
namespace
{
constexpr int SMALLEST_LEVEL = 256;
constexpr size_t MOST_STAGING = size_t(32) << 20;

void changeLayout(VkCommandBuffer commands, VkImage image, uint32_t level, uint32_t count, VkImageLayout from, VkImageLayout to)
{
    const bool is_read = to == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkImageMemoryBarrier barrier = imageBarrier(image, from, to,
        from == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL ? VK_ACCESS_TRANSFER_WRITE_BIT : VkAccessFlags(0),
        to == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL ? VK_ACCESS_TRANSFER_WRITE_BIT :
        is_read ? VK_ACCESS_SHADER_READ_BIT : VK_ACCESS_TRANSFER_READ_BIT);
    barrier.subresourceRange.baseMipLevel = level;
    barrier.subresourceRange.levelCount = count;
    imageBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
        is_read ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_TRANSFER_BIT, barrier);
}

void makeLevels(VkCommandBuffer commands, VkImage image, model::Size size, uint32_t levels)
{
    const auto side = [](int32_t whole, uint32_t level) { return std::max(whole >> level, 1); };
    for (uint32_t level = 1; level < levels; ++level)
    {
        changeLayout(commands, image, level - 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        const VkImageBlit blit{.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level - 1, 0, 1},
            .srcOffsets = {{}, {side(size.width, level - 1), side(size.height, level - 1), 1}},
            .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1},
            .dstOffsets = {{}, {side(size.width, level), side(size.height, level), 1}}};
        vkCmdBlitImage(commands, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            1, &blit, VK_FILTER_LINEAR);
    }
    if (levels > 1)
        changeLayout(commands, image, 0, levels - 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    changeLayout(commands, image, levels - 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}
}

int32_t PhotoTexture::largestSide(const Device & device)
{
    VkPhysicalDeviceProperties properties;
    vkGetPhysicalDeviceProperties(device.info().handle, &properties);
    return int32_t(properties.limits.maxImageDimension2D);
}

PhotoTexture::PhotoTexture(Device & device, const model::Image & photo) : m_size(photo.size)
{
    const size_t width = size_t(photo.size.width), height = size_t(photo.size.height);
    if (photo.format != model::OutputFormat::Rgb8 || width == 0 || photo.pixels.size() != width * height * 3)
        throw Failure("the photo has an unexpected format");
    const uint32_t levels = std::max(std::bit_width(uint32_t(std::max(photo.size.width, photo.size.height) / SMALLEST_LEVEL)), 1);
    VkImageCreateInfo info = imageInfo(VK_FORMAT_R8G8B8A8_UNORM, {uint32_t(width), uint32_t(height)},
        VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    info.mipLevels = levels;
    m_image = Image(device, device.allocator(), info);

    const size_t rows = std::clamp(MOST_STAGING / (width * 4), size_t(1), height);
    const Buffer staging(device.allocator(), rows * width * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    for (size_t top = 0; top < height; top += rows)
    {
        const size_t count = std::min(rows, height - top);
        const std::byte * in = photo.pixels.data() + top * width * 3;
        std::byte * out = staging.data();
        for (const std::byte * end = in + count * width * 3; in != end; in += 3, out += 4)
        {
            out[0] = in[0];
            out[1] = in[1];
            out[2] = in[2];
            out[3] = std::byte(255);
        }
        staging.flush();
        device.run([&](VkCommandBuffer commands) {
            if (top == 0)
                changeLayout(commands, m_image, 0, levels, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            const VkBufferImageCopy copy{.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                .imageOffset = {0, int32_t(top), 0},
                .imageExtent = {uint32_t(width), uint32_t(count), 1}};
            vkCmdCopyBufferToImage(commands, staging, m_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            if (top + count == height)
                makeLevels(commands, m_image, photo.size, levels);
        });
    }
}

VkImageView PhotoTexture::view() const
{
    return m_image.view();
}

model::Size PhotoTexture::size() const
{
    return m_size;
}
}
