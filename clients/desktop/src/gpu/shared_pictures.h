#pragma once

#include <array>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <model/image.h>
#include "gpu/device.h"
#include "system/system.h"

namespace desktop::gpu
{
class SharedPicture;

/// Images that another library writes and the window shows without a copy. Three are enough: one is on the screen, one
/// is ready and one is being written.
class SharedPictures : public std::enable_shared_from_this<SharedPictures>
{
public:
    static constexpr int COUNT = 3;
    static constexpr VkFormat FORMAT = VK_FORMAT_R8G8B8A8_UNORM;
    static constexpr VkImageUsageFlags USAGE = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT |
        VK_IMAGE_USAGE_TRANSFER_SRC_BIT;

    /// Many drivers cannot share. That is no error.
    static bool isPossible(const Device & device);

    explicit SharedPictures(Device & device);
    ~SharedPictures();

    /// For the thread that writes. Waits until an image is free and returns null after stop(). The image belongs to the
    /// writer until the result is dropped or shown. Throws Failure.
    std::shared_ptr<SharedPicture> take(model::Size size);
    void stop();
private:
    friend class SharedPicture;

    struct Slot
    {
        model::Size size;
        uint64_t generation = 0;
        uint64_t bytes = 0;
        bool dedicated = false;
        bool free = true;
        uint64_t last_use = 0;
        OwnedMemory memory;
        OwnedImage image;
        OwnedImageView view;
        system::MemoryHandle handle = system::NO_MEMORY;
    };

    void resize(Slot & slot, model::Size size);
    void giveBack(int index, uint64_t last_use);

    Device & m_device;
    std::mutex m_mutex;
    std::condition_variable m_changed;
    bool m_stopped = false;
    uint64_t m_generation = 0;
    std::array<Slot, COUNT> m_slots;
};

/// One of the images, until this object is dropped. The writer must have finished before it hands the object over.
class SharedPicture
{
public:
    SharedPicture(std::shared_ptr<SharedPictures> owner, int index);
    ~SharedPicture();
    SharedPicture(const SharedPicture &) = delete;
    SharedPicture & operator=(const SharedPicture &) = delete;

    /// What the other library needs to open the memory. An image with the same index and generation is the same one,
    /// so it has to be opened only once.
    int index() const;
    uint64_t generation() const;
    model::Size size() const;
    system::MemoryHandle handle() const;
    uint64_t bytes() const;
    bool isDedicated() const;

    VkImage image() const;
    VkImageView view() const;
    /// The image is free when the commands with this number have finished.
    void usedUntil(uint64_t number);
private:
    std::shared_ptr<SharedPictures> m_owner;
    int m_index;
    uint64_t m_last_use = 0;
};
}
