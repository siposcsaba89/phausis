#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>
#include "gpu/memory.h"

namespace desktop::gpu
{
/// The same graphics chip has the same number in Vulkan and OpenCL.
using DeviceUuid = std::array<uint8_t, 16>;

struct DeviceInfo
{
    static constexpr uint32_t NO_FAMILY = UINT32_MAX;

    VkPhysicalDevice handle = nullptr;
    std::string name;
    std::string driver;
    VkPhysicalDeviceType type = VK_PHYSICAL_DEVICE_TYPE_OTHER;
    uint32_t version = 0;
    DeviceUuid uuid{};
    uint32_t family = NO_FAMILY; /// can draw and show pictures in the window
    std::set<std::string> extensions;
};

bool isUsable(const DeviceInfo & device);
/// The chip of the renderer if it can show pictures, otherwise the fastest kind. Null when none can.
const DeviceInfo * chooseDevice(std::span<const DeviceInfo> devices, const std::optional<DeviceUuid> & renderer);

struct ValidationLog
{
    std::mutex mutex;
    int count = 0;
    std::vector<std::string> messages;
};

class Instance
{
public:
    /// The validation layer is used only when it is installed.
    Instance(std::vector<const char *> extensions, bool validation);
    ~Instance();
    Instance(const Instance &) = delete;
    Instance & operator=(const Instance &) = delete;

    operator VkInstance() const { return m_instance; }
    std::vector<DeviceInfo> devices(VkSurfaceKHR surface) const;
    bool isValidating() const;
    /// Also usable after the end of the instance.
    std::shared_ptr<ValidationLog> log() const;
private:
    VkInstance m_instance = nullptr;
    VkDebugUtilsMessengerEXT m_messenger = nullptr;
    bool m_validating = false;
    std::shared_ptr<ValidationLog> m_log = std::make_shared<ValidationLog>();
};

/// Every use of the queue goes through this class, so several threads can share it.
class Device
{
public:
    Device(const Instance & instance, const DeviceInfo & info);
    ~Device();
    Device(const Device &) = delete;
    Device & operator=(const Device &) = delete;

    operator VkDevice() const { return m_device; }
    const DeviceInfo & info() const;
    VmaAllocator allocator() const;

    /// Returns a number for wait().
    uint64_t submit(VkSubmitInfo info);
    VkResult present(const VkPresentInfoKHR & info);
    uint64_t finished() const;
    void wait(uint64_t number) const;
    void waitForAll();
    /// Runs the commands and waits for them.
    void run(const std::function<void(VkCommandBuffer)> & record);
    uint32_t memoryType(uint32_t allowed, VkMemoryPropertyFlags wanted) const;
private:
    DeviceInfo m_info;
    VkDevice m_device = nullptr;
    VkQueue m_queue = nullptr;
    VmaAllocator m_allocator = nullptr;
    std::mutex m_queue_mutex;
    VkSemaphore m_timeline = nullptr;
    uint64_t m_last = 0;
};
}
