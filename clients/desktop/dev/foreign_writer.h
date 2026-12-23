#pragma once

#include <array>
#include <memory>
#include <model/image.h>
#include "gpu/device.h"
#include "gpu/shared_pictures.h"

namespace desktop::dev
{
/// Plays the part of OpenCL: a second Vulkan device that opens the memory of the shared pictures and writes into them.
/// Belongs to one thread. Throws gpu::Failure.
class ForeignWriter
{
public:
    explicit ForeignWriter(const gpu::Device & window_device);
    ~ForeignWriter();
    ForeignWriter(const ForeignWriter &) = delete;
    ForeignWriter & operator=(const ForeignWriter &) = delete;

    /// Returns when the picture is finished.
    void write(const gpu::SharedPicture & picture, const model::Image & pixels);
private:
    struct Opened
    {
        uint64_t generation = 0;
        VkDeviceMemory memory = nullptr;
        VkImage image = nullptr;
    };

    void open(const gpu::SharedPicture & picture, Opened & opened);
    void close(Opened & opened);
    void createStaging(VkDeviceSize bytes);

    const gpu::Device & m_window_device;
    VkDevice m_device = nullptr;
    VolkDeviceTable m_vk{};
    VkQueue m_queue = nullptr;
    VkCommandPool m_pool = nullptr;
    VkCommandBuffer m_commands = nullptr;
    VkBuffer m_staging = nullptr;
    VkDeviceMemory m_staging_memory = nullptr;
    VkDeviceSize m_staging_bytes = 0;
    void * m_mapped = nullptr;
    std::array<Opened, gpu::SharedPictures::COUNT> m_opened;
};
}
