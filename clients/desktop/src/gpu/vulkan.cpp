#include "gpu/vulkan.h"

#include <format>

namespace desktop::gpu
{
void check(VkResult result, const char * action)
{
    if (result == VK_ERROR_SURFACE_LOST_KHR)
        throw SurfaceLost(std::format("{} failed, because the window has lost its surface", action));
    if (result != VK_SUCCESS)
        throw Failure(std::format("{} failed with Vulkan error {}", action, int(result)));
}

VkImageMemoryBarrier imageBarrier(VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags source,
    VkAccessFlags target, uint32_t from_family, uint32_t to_family)
{
    return {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .srcAccessMask = source,
            .dstAccessMask = target,
            .oldLayout = from,
            .newLayout = to,
            .srcQueueFamilyIndex = from_family,
            .dstQueueFamilyIndex = to_family,
            .image = image,
            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
}

void imageBarrier(VkCommandBuffer commands, VkPipelineStageFlags from, VkPipelineStageFlags to,
    const VkImageMemoryBarrier & barrier)
{
    vkCmdPipelineBarrier(commands, from, to, 0, 0, nullptr, 0, nullptr, 1, &barrier);
}

VkImageViewCreateInfo viewInfo(VkImage image, VkFormat format)
{
    return {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .image = image,
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = format,
            .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
}
}
