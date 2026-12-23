#pragma once

#include <cstddef>
#include "gpu/vulkan.h"
#include <vk_mem_alloc.h>

namespace desktop::gpu
{
enum class HostAccess
{
    Write,
    Read
};

/// Always visible to the program.
class Buffer
{
public:
    Buffer() = default;
    Buffer(VmaAllocator allocator, VkDeviceSize size, VkBufferUsageFlags usage, HostAccess access = HostAccess::Write);
    Buffer(Buffer && other) noexcept;
    Buffer & operator=(Buffer && other) noexcept;
    ~Buffer();

    operator VkBuffer() const { return m_buffer; }
    std::byte * data() const { return m_data; }
    void flush() const;
    void invalidate() const;
private:
    VmaAllocator m_allocator = nullptr;
    VkBuffer m_buffer = nullptr;
    VmaAllocation m_memory = nullptr;
    std::byte * m_data = nullptr;
};

class Image
{
public:
    Image() = default;
    Image(VkDevice device, VmaAllocator allocator, const VkImageCreateInfo & info,
        VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT);
    Image(Image && other) noexcept;
    Image & operator=(Image && other) noexcept;
    ~Image();

    operator VkImage() const { return m_image; }
    VkImageView view() const { return m_view; }
private:
    VmaAllocator m_allocator = nullptr;
    VkImage m_image = nullptr;
    VmaAllocation m_memory = nullptr;
    OwnedImageView m_view;
};

VkImageCreateInfo imageInfo(VkFormat format, VkExtent2D size, VkImageUsageFlags usage,
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT);
}
