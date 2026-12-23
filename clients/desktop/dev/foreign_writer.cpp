#include "dev/foreign_writer.h"

#include <cstring>

namespace desktop::dev
{
using gpu::check;

ForeignWriter::ForeignWriter(const gpu::Device & window_device) :
    m_window_device(window_device)
{
    const float priority = 1.0f;
    const VkDeviceQueueCreateInfo queue{.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = window_device.info().family,
        .queueCount = 1,
        .pQueuePriorities = &priority};
    const char * extension = system::MEMORY_EXTENSION;
    const VkDeviceCreateInfo info{.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &queue,
        .enabledExtensionCount = 1,
        .ppEnabledExtensionNames = &extension};
    check(vkCreateDevice(window_device.info().handle, &info, nullptr, &m_device), "starting the test writer");
    volkLoadDeviceTable(&m_vk, m_device);
    m_vk.vkGetDeviceQueue(m_device, window_device.info().family, 0, &m_queue);
    const VkCommandPoolCreateInfo pool{.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
        .queueFamilyIndex = window_device.info().family};
    check(m_vk.vkCreateCommandPool(m_device, &pool, nullptr, &m_pool), "starting the test writer");
    const VkCommandBufferAllocateInfo buffer{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = m_pool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1};
    check(m_vk.vkAllocateCommandBuffers(m_device, &buffer, &m_commands), "starting the test writer");
}

ForeignWriter::~ForeignWriter()
{
    for (Opened & opened : m_opened)
        close(opened);
    m_vk.vkDestroyBuffer(m_device, m_staging, nullptr);
    m_vk.vkFreeMemory(m_device, m_staging_memory, nullptr);
    m_vk.vkDestroyCommandPool(m_device, m_pool, nullptr);
    m_vk.vkDestroyDevice(m_device, nullptr);
}

void ForeignWriter::createStaging(VkDeviceSize bytes)
{
    if (bytes <= m_staging_bytes)
        return;
    m_vk.vkDestroyBuffer(m_device, m_staging, nullptr);
    m_vk.vkFreeMemory(m_device, m_staging_memory, nullptr);
    m_staging = nullptr;
    m_staging_memory = nullptr;
    m_staging_bytes = 0;
    const VkBufferCreateInfo info{.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = bytes,
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT};
    check(m_vk.vkCreateBuffer(m_device, &info, nullptr, &m_staging), "reserving memory");
    VkMemoryRequirements needs;
    m_vk.vkGetBufferMemoryRequirements(m_device, m_staging, &needs);
    const VkMemoryAllocateInfo memory{.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize = needs.size,
        .memoryTypeIndex = m_window_device.memoryType(needs.memoryTypeBits,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT)};
    check(m_vk.vkAllocateMemory(m_device, &memory, nullptr, &m_staging_memory), "reserving memory");
    check(m_vk.vkBindBufferMemory(m_device, m_staging, m_staging_memory, 0), "reserving memory");
    check(m_vk.vkMapMemory(m_device, m_staging_memory, 0, VK_WHOLE_SIZE, 0, &m_mapped), "reserving memory");
    m_staging_bytes = bytes;
}

void ForeignWriter::close(Opened & opened)
{
    m_vk.vkDestroyImage(m_device, opened.image, nullptr);
    m_vk.vkFreeMemory(m_device, opened.memory, nullptr);
    opened = {};
}

void ForeignWriter::open(const gpu::SharedPicture & picture, Opened & opened)
{
    close(opened);
    const VkExternalMemoryImageCreateInfo external{.sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,
        .handleTypes = system::MEMORY_HANDLE_TYPE};
    VkImageCreateInfo info = gpu::imageInfo(gpu::SharedPictures::FORMAT,
        {uint32_t(picture.size().width), uint32_t(picture.size().height)}, gpu::SharedPictures::USAGE);
    info.usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    info.pNext = &external;
    check(m_vk.vkCreateImage(m_device, &info, nullptr, &opened.image), "opening a shared image");
    VkMemoryRequirements needs;
    m_vk.vkGetImageMemoryRequirements(m_device, opened.image, &needs);
    const VkMemoryDedicatedAllocateInfo dedicated{.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO,
        .image = opened.image};
    const VkImportMemoryWin32HandleInfoKHR import{.sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_WIN32_HANDLE_INFO_KHR,
        .pNext = picture.isDedicated() ? &dedicated : nullptr,
        .handleType = system::MEMORY_HANDLE_TYPE,
        .handle = picture.handle()};
    const VkMemoryAllocateInfo memory{.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .pNext = &import,
        .allocationSize = picture.bytes(),
        .memoryTypeIndex = m_window_device.memoryType(needs.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
    check(m_vk.vkAllocateMemory(m_device, &memory, nullptr, &opened.memory), "opening a shared image");
    check(m_vk.vkBindImageMemory(m_device, opened.image, opened.memory, 0), "opening a shared image");
    opened.generation = picture.generation();
}

void ForeignWriter::write(const gpu::SharedPicture & picture, const model::Image & pixels)
{
    Opened & opened = m_opened[size_t(picture.index())];
    if (opened.generation != picture.generation())
        open(picture, opened);
    createStaging(pixels.pixels.size());
    std::memcpy(m_mapped, pixels.pixels.data(), pixels.pixels.size());

    const uint32_t family = m_window_device.info().family;
    const VkCommandBufferBeginInfo begin{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    check(m_vk.vkBeginCommandBuffer(m_commands, &begin), "writing a shared image");
    const VkImageMemoryBarrier acquire = gpu::imageBarrier(opened.image, VK_IMAGE_LAYOUT_GENERAL,
        VK_IMAGE_LAYOUT_GENERAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_QUEUE_FAMILY_EXTERNAL, family);
    m_vk.vkCmdPipelineBarrier(m_commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0,
        nullptr, 0, nullptr, 1, &acquire);
    const VkBufferImageCopy copy{.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .imageExtent = {uint32_t(pixels.size.width), uint32_t(pixels.size.height), 1}};
    m_vk.vkCmdCopyBufferToImage(m_commands, m_staging, opened.image, VK_IMAGE_LAYOUT_GENERAL, 1, &copy);
    const VkImageMemoryBarrier release = gpu::imageBarrier(opened.image, VK_IMAGE_LAYOUT_GENERAL,
        VK_IMAGE_LAYOUT_GENERAL, VK_ACCESS_TRANSFER_WRITE_BIT, 0, family, VK_QUEUE_FAMILY_EXTERNAL);
    m_vk.vkCmdPipelineBarrier(m_commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0,
        nullptr, 0, nullptr, 1, &release);
    check(m_vk.vkEndCommandBuffer(m_commands), "writing a shared image");
    const VkSubmitInfo submit{.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .commandBufferCount = 1,
        .pCommandBuffers = &m_commands};
    check(m_vk.vkQueueSubmit(m_queue, 1, &submit, nullptr), "writing a shared image");
    check(m_vk.vkQueueWaitIdle(m_queue), "writing a shared image");
}
}
