#pragma once

#include <array>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <model/image.h>
#include <render/display.h>
#include "gpu/device.h"
#include "gpu/memory.h"

namespace desktop::gpu
{
class DisplayPicture;

/// Images that the renderer writes and the window shows without a copy. They take turns: one is on the screen, one is
/// ready, one is being written, and one can be kept for the comparison of before and after. Side by side, both sides need two
/// of them, one waits for the other side and one is being written. The small whole photo needs two more, and two photos of the gallery next to each
/// other four, while those of the editor stay. With fewer images the writer could wait forever.
class DisplayPictures final : public render::Display, public std::enable_shared_from_this<DisplayPictures>
{
public:
    static constexpr int COUNT = 12;
    static constexpr int USUAL_COUNT = 4;
    static constexpr VkFormat FORMAT = VK_FORMAT_R8G8B8A8_UNORM;

    explicit DisplayPictures(Device & device);

    const napalm::vulkan::SharedDevice & device() const override;
    /// Returns null after stop(). The image belongs to the writer until the result is dropped or shown.
    std::shared_ptr<render::WindowImage> take(model::Size size) override;
    void stop();
    /// Gives back the memory that only a comparison side by side needs.
    void trim();
private:
    friend class DisplayPicture;

    struct Slot
    {
        model::Size size;
        uint64_t generation = 0;
        bool free = true;
        uint64_t last_use = 0;
        Image image;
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

/// One of the images, until this object is dropped.
class DisplayPicture final : public render::WindowImage
{
public:
    DisplayPicture(std::shared_ptr<DisplayPictures> owner, int index);
    ~DisplayPicture() override;
    DisplayPicture(const DisplayPicture &) = delete;
    DisplayPicture & operator=(const DisplayPicture &) = delete;

    /// An image with the same index and generation is the same one.
    int index() const;
    uint64_t generation() const;
    VkImage image() const override;
    VkImageView view() const override;
    /// The image is free when the commands with this number have finished.
    void usedUntil(uint64_t number);
private:
    const std::shared_ptr<DisplayPictures> m_owner;
    const int m_index;
    uint64_t m_last_use = 0;
};
}
