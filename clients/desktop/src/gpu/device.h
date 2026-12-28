#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <napalm/vulkan/device.h>
#include "gpu/memory.h"

namespace desktop::gpu
{
struct DeviceInfo
{
    static constexpr uint32_t NO_FAMILY = UINT32_MAX;

    VkPhysicalDevice handle = nullptr;
    std::string id; /// the same after a restart and with another driver. Empty when it is not known
    std::string name;
    std::string driver;
    VkPhysicalDeviceType type = VK_PHYSICAL_DEVICE_TYPE_OTHER;
    uint32_t version = 0;
    bool runs_kernels = false;
    uint32_t kernel_family = NO_FAMILY; /// can be the same as family
    uint32_t family = NO_FAMILY; /// can draw and show pictures in the window
    std::set<std::string> extensions;
};

bool isUsable(const DeviceInfo & device);
/// Those that a user can choose.
std::vector<DeviceInfo> choicesOf(std::span<const DeviceInfo> devices);
/// The wanted one, by its id or a part of its name, when the user could choose it. Otherwise the fastest kind that can show
/// pictures, or the integrated one to save energy, and one that also runs the kernels first. Null when there is none.
const DeviceInfo * chooseDevice(std::span<const DeviceInfo> devices, std::string_view wanted = {}, bool saves_energy = false);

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
    /// Before a renderer with a device of its own is created. Its instance would replace the functions of this one, and
    /// it knows none for windows.
    void shareFunctionsWithKernels() const;
    bool isValidating() const;
    /// Also usable after the end of the instance.
    std::shared_ptr<ValidationLog> log() const;
private:
    VkInstance m_instance = nullptr;
    VkDebugUtilsMessengerEXT m_messenger = nullptr;
    bool m_validating = false;
    std::shared_ptr<ValidationLog> m_log = std::make_shared<ValidationLog>();
};

/// Every use of the queue goes through this class, so several threads can share it. The kernels have their own queue when
/// the chip has a family for them, otherwise they share this one.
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
    const napalm::vulkan::SharedDevice & forKernels() const;

    /// Returns a number for wait().
    uint64_t submit(VkSubmitInfo info);
    VkResult present(const VkPresentInfoKHR & info);
    uint64_t finished() const;
    void wait(uint64_t number) const;
    void waitForAll();
    /// Runs the commands and waits for them.
    void run(const std::function<void(VkCommandBuffer)> & record);
private:
    DeviceInfo m_info;
    VkDevice m_device = nullptr;
    VkQueue m_queue = nullptr;
    VmaAllocator m_allocator = nullptr;
    std::mutex m_queue_mutex;
    napalm::vulkan::SharedDevice m_for_kernels;
    VkSemaphore m_timeline = nullptr;
    uint64_t m_last = 0;
};
}
