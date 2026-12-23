#include "gpu/vulkan.h"

#define VMA_IMPLEMENTATION
#define VMA_STATIC_VULKAN_FUNCTIONS 0
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 1
#include "gpu/memory.h"

#include <utility>

namespace desktop::gpu
{
Buffer::Buffer(VmaAllocator allocator, VkDeviceSize size, VkBufferUsageFlags usage, HostAccess access) :
    m_allocator(allocator)
{
    const VkBufferCreateInfo info{.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size, .usage = usage};
    const VmaAllocationCreateInfo place{
        .flags = VmaAllocationCreateFlags(VMA_ALLOCATION_CREATE_MAPPED_BIT |
            (access == HostAccess::Write ? VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT :
                                           VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT)),
        .usage = VMA_MEMORY_USAGE_AUTO};
    VmaAllocationInfo mapped;
    check(vmaCreateBuffer(allocator, &info, &place, &m_buffer, &m_memory, &mapped), "creating a buffer");
    m_data = static_cast<std::byte *>(mapped.pMappedData);
}

Buffer::Buffer(Buffer && other) noexcept
{
    *this = std::move(other);
}

Buffer & Buffer::operator=(Buffer && other) noexcept
{
    std::swap(m_allocator, other.m_allocator);
    std::swap(m_buffer, other.m_buffer);
    std::swap(m_memory, other.m_memory);
    std::swap(m_data, other.m_data);
    return *this;
}

Buffer::~Buffer()
{
    if (m_buffer)
        vmaDestroyBuffer(m_allocator, m_buffer, m_memory);
}

void Buffer::flush() const
{
    check(vmaFlushAllocation(m_allocator, m_memory, 0, VK_WHOLE_SIZE), "writing a buffer");
}

void Buffer::invalidate() const
{
    check(vmaInvalidateAllocation(m_allocator, m_memory, 0, VK_WHOLE_SIZE), "reading a buffer");
}

Image::Image(VkDevice device, VmaAllocator allocator, const VkImageCreateInfo & info, VkImageAspectFlags aspect) :
    m_allocator(allocator)
{
    const bool transient = info.usage & VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT;
    const VmaAllocationCreateInfo place{.usage = VMA_MEMORY_USAGE_AUTO,
        .preferredFlags = transient ? VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT : VkMemoryPropertyFlags(0)};
    check(vmaCreateImage(allocator, &info, &place, &m_image, &m_memory, nullptr), "creating an image");
    VkImageViewCreateInfo view = viewInfo(m_image, info.format);
    view.subresourceRange.aspectMask = aspect;
    view.subresourceRange.levelCount = info.mipLevels;
    try
    {
        m_view = create<OwnedImageView>(device, vkCreateImageView, view, "creating an image view");
    }
    catch (...)
    {
        vmaDestroyImage(m_allocator, m_image, m_memory);
        throw;
    }
}

Image::Image(Image && other) noexcept
{
    *this = std::move(other);
}

Image & Image::operator=(Image && other) noexcept
{
    std::swap(m_allocator, other.m_allocator);
    std::swap(m_image, other.m_image);
    std::swap(m_memory, other.m_memory);
    std::swap(m_view, other.m_view);
    return *this;
}

Image::~Image()
{
    m_view = {};
    if (m_image)
        vmaDestroyImage(m_allocator, m_image, m_memory);
}

VkImageCreateInfo imageInfo(VkFormat format, VkExtent2D size, VkImageUsageFlags usage, VkSampleCountFlagBits samples)
{
    return {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .imageType = VK_IMAGE_TYPE_2D,
            .format = format,
            .extent = {size.width, size.height, 1},
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = samples,
            .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = usage};
}
}
