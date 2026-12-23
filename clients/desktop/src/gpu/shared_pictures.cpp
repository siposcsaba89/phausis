#include "gpu/shared_pictures.h"

#include <algorithm>

namespace desktop::gpu
{
namespace
{
VkExternalMemoryFeatureFlags sharingFeatures(const DeviceInfo & device)
{
    if (!device.extensions.contains(system::MEMORY_EXTENSION))
        return 0;
    const VkPhysicalDeviceExternalImageFormatInfo external{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO,
        .handleType = system::MEMORY_HANDLE_TYPE};
    const VkPhysicalDeviceImageFormatInfo2 query{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2,
        .pNext = &external,
        .format = SharedPictures::FORMAT,
        .type = VK_IMAGE_TYPE_2D,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = SharedPictures::USAGE};
    VkExternalImageFormatProperties answer{.sType = VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES};
    VkImageFormatProperties2 properties{.sType = VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2, .pNext = &answer};
    if (vkGetPhysicalDeviceImageFormatProperties2(device.handle, &query, &properties) != VK_SUCCESS)
        return 0;
    return answer.externalMemoryProperties.externalMemoryFeatures;
}
}

bool SharedPictures::isPossible(const Device & device)
{
    return sharingFeatures(device.info()) & VK_EXTERNAL_MEMORY_FEATURE_EXPORTABLE_BIT;
}

SharedPictures::SharedPictures(Device & device) :
    m_device(device)
{
}

SharedPictures::~SharedPictures()
{
    for (Slot & slot : m_slots)
        system::closeMemory(slot.handle);
}

std::shared_ptr<SharedPicture> SharedPictures::take(model::Size size)
{
    int index = 0;
    {
        std::unique_lock lock(m_mutex);
        auto free = m_slots.end();
        m_changed.wait(lock, [&] {
            free = std::ranges::find(m_slots, true, &Slot::free);
            return m_stopped || free != m_slots.end();
        });
        if (m_stopped)
            return nullptr;
        free->free = false;
        index = int(free - m_slots.begin());
    }
    auto picture = std::make_shared<SharedPicture>(shared_from_this(), index);
    Slot & slot = m_slots[index];
    picture->usedUntil(slot.last_use);
    m_device.wait(slot.last_use);
    if (slot.size != size)
        resize(slot, size);
    return picture;
}

void SharedPictures::stop()
{
    const std::lock_guard lock(m_mutex);
    m_stopped = true;
    m_changed.notify_all();
}

void SharedPictures::giveBack(int index, uint64_t last_use)
{
    const std::lock_guard lock(m_mutex);
    m_slots[index].last_use = last_use;
    m_slots[index].free = true;
    m_changed.notify_all();
}

void SharedPictures::resize(Slot & slot, model::Size size)
{
    system::closeMemory(slot.handle);
    const uint64_t last_use = slot.last_use;
    slot.view = {};
    slot.image = {};
    slot.memory = {};
    slot.size = {};
    slot.handle = system::NO_MEMORY;
    slot.last_use = last_use;
    slot.generation = 0;

    const VkExternalMemoryImageCreateInfo external{.sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,
        .handleTypes = system::MEMORY_HANDLE_TYPE};
    VkImageCreateInfo info = imageInfo(FORMAT, {uint32_t(size.width), uint32_t(size.height)}, USAGE);
    info.pNext = &external;
    slot.image = create<OwnedImage>(m_device, vkCreateImage, info, "creating a shared image");

    VkMemoryDedicatedRequirements dedicated{.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS};
    VkMemoryRequirements2 needs{.sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, .pNext = &dedicated};
    const VkImageMemoryRequirementsInfo2 query{.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2,
        .image = slot.image};
    vkGetImageMemoryRequirements2(m_device, &query, &needs);
    slot.dedicated = dedicated.requiresDedicatedAllocation ||
        sharingFeatures(m_device.info()) & VK_EXTERNAL_MEMORY_FEATURE_DEDICATED_ONLY_BIT;
    slot.bytes = needs.memoryRequirements.size;

    const VkMemoryDedicatedAllocateInfo for_image{.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO,
        .image = slot.image};
    const VkExportMemoryAllocateInfo exported{.sType = VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO,
        .pNext = slot.dedicated ? &for_image : nullptr,
        .handleTypes = system::MEMORY_HANDLE_TYPE};
    const VkMemoryAllocateInfo allocation{.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .pNext = &exported,
        .allocationSize = slot.bytes,
        .memoryTypeIndex = m_device.memoryType(needs.memoryRequirements.memoryTypeBits,
            VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
    slot.memory = create<OwnedMemory>(m_device, vkAllocateMemory, allocation, "reserving a shared image");
    check(vkBindImageMemory(m_device, slot.image, slot.memory, 0), "reserving a shared image");
    slot.view = create<OwnedImageView>(m_device, vkCreateImageView, viewInfo(slot.image, FORMAT),
        "creating an image view");
    check(system::exportMemory(m_device, slot.memory, slot.handle), "sharing an image");
    m_device.run([&](VkCommandBuffer commands) {
        imageBarrier(commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
            imageBarrier(slot.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 0, 0, m_device.info().family,
                VK_QUEUE_FAMILY_EXTERNAL));
    });
    {
        const std::lock_guard lock(m_mutex);
        slot.generation = ++m_generation;
    }
    slot.size = size;
}

SharedPicture::SharedPicture(std::shared_ptr<SharedPictures> owner, int index) :
    m_owner(std::move(owner)), m_index(index)
{
}

SharedPicture::~SharedPicture()
{
    m_owner->giveBack(m_index, m_last_use);
}

int SharedPicture::index() const
{
    return m_index;
}

uint64_t SharedPicture::generation() const
{
    return m_owner->m_slots[m_index].generation;
}

model::Size SharedPicture::size() const
{
    return m_owner->m_slots[m_index].size;
}

system::MemoryHandle SharedPicture::handle() const
{
    return m_owner->m_slots[m_index].handle;
}

uint64_t SharedPicture::bytes() const
{
    return m_owner->m_slots[m_index].bytes;
}

bool SharedPicture::isDedicated() const
{
    return m_owner->m_slots[m_index].dedicated;
}

VkImage SharedPicture::image() const
{
    return m_owner->m_slots[m_index].image;
}

VkImageView SharedPicture::view() const
{
    return m_owner->m_slots[m_index].view;
}

void SharedPicture::usedUntil(uint64_t number)
{
    m_last_use = number;
}
}
