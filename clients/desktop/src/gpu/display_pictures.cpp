#include "gpu/display_pictures.h"

#include <algorithm>
#include <span>

namespace desktop::gpu
{
DisplayPictures::DisplayPictures(Device & device) :
    m_device(device)
{
}

const napalm::vulkan::SharedDevice & DisplayPictures::device() const
{
    return m_device.forKernels();
}

std::shared_ptr<render::WindowImage> DisplayPictures::take(model::Size size)
{
    int index = 0;
    {
        std::unique_lock lock(m_mutex);
        auto free = m_slots.end();
        m_changed.wait(lock, [&] {
            free = std::ranges::find_if(m_slots, [&](const Slot & slot) { return slot.free && slot.size == size; });
            if (free == m_slots.end())
                free = std::ranges::find(m_slots, true, &Slot::free);
            return m_stopped || free != m_slots.end();
        });
        if (m_stopped)
            return nullptr;
        free->free = false;
        index = int(free - m_slots.begin());
    }
    Slot & slot = m_slots[index];
    auto picture = std::make_shared<DisplayPicture>(shared_from_this(), index);
    picture->usedUntil(slot.last_use);
    m_device.wait(slot.last_use);
    if (slot.size != size)
        resize(slot, size);
    return picture;
}

void DisplayPictures::stop()
{
    const std::lock_guard lock(m_mutex);
    m_stopped = true;
    m_changed.notify_all();
}

void DisplayPictures::trim()
{
    const std::lock_guard lock(m_mutex);
    for (Slot & slot : std::span(m_slots).subspan(USUAL_COUNT))
        if (slot.free && slot.size != model::Size())
        {
            m_device.wait(slot.last_use);
            slot.size = {};
            slot.image = {};
        }
}

void DisplayPictures::giveBack(int index, uint64_t last_use)
{
    const std::lock_guard lock(m_mutex);
    m_slots[index].last_use = last_use;
    m_slots[index].free = true;
    m_changed.notify_all();
}

void DisplayPictures::resize(Slot & slot, model::Size size)
{
    slot.size = {};
    slot.image = {};
    VkImageCreateInfo info = imageInfo(FORMAT, {uint32_t(size.width), uint32_t(size.height)},
        VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    const std::array families{m_device.info().family, m_device.info().kernel_family};
    if (families[0] != families[1])
    {
        info.sharingMode = VK_SHARING_MODE_CONCURRENT;
        info.queueFamilyIndexCount = uint32_t(families.size());
        info.pQueueFamilyIndices = families.data();
    }
    slot.image = Image(m_device, m_device.allocator(), info);
    slot.generation = ++m_generation;
    slot.size = size;
}

DisplayPicture::DisplayPicture(std::shared_ptr<DisplayPictures> owner, int index) :
    m_owner(std::move(owner)), m_index(index)
{
}

DisplayPicture::~DisplayPicture()
{
    m_owner->giveBack(m_index, m_last_use);
}

int DisplayPicture::index() const
{
    return m_index;
}

uint64_t DisplayPicture::generation() const
{
    return m_owner->m_slots[m_index].generation;
}

VkImage DisplayPicture::image() const
{
    return m_owner->m_slots[m_index].image;
}

VkImageView DisplayPicture::view() const
{
    return m_owner->m_slots[m_index].image.view();
}

void DisplayPicture::usedUntil(uint64_t number)
{
    m_last_use = number;
}
}
