#include "gpu/device_notes.h"

#include <format>
#include <string>
#include <log/log.h>
#include <napalm/napalm.h>

namespace desktop::gpu
{
namespace
{
const char * nameOf(VkPhysicalDeviceType type)
{
    switch (type)
    {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return "own memory";
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return "shared memory";
    case VK_PHYSICAL_DEVICE_TYPE_CPU: return "software";
    default: return "other kind";
    }
}

uint64_t memoryOf(VkPhysicalDevice device)
{
    VkPhysicalDeviceMemoryProperties memory;
    vkGetPhysicalDeviceMemoryProperties(device, &memory);
    uint64_t size = 0;
    for (uint32_t i = 0; i < memory.memoryHeapCount; ++i)
        if (memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
            size += memory.memoryHeaps[i].size;
    return size;
}

std::string describe(const DeviceInfo & device)
{
    VkPhysicalDeviceMaintenance3Properties more{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_3_PROPERTIES};
    VkPhysicalDeviceProperties2 all{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &more};
    vkGetPhysicalDeviceProperties2(device.handle, &all);
    const VkPhysicalDeviceLimits & limits = all.properties.limits;
    const std::string missing = napalm::vulkan::describeDevice(device.handle).missing;
    return std::format("{}, {:.1f} GB, Vulkan {}.{}.{}, driver {}; largest picture {}, buffer {} MB, allocation {} MB; {}",
        nameOf(device.type), double(memoryOf(device.handle)) / (1 << 30), VK_API_VERSION_MAJOR(device.version),
        VK_API_VERSION_MINOR(device.version), VK_API_VERSION_PATCH(device.version), device.driver, limits.maxImageDimension2D,
        limits.maxStorageBufferRange >> 20, more.maxMemoryAllocationSize >> 20,
        missing.empty() ? "runs the kernels" : "cannot run the kernels: " + missing);
}
}

void noteDevices(std::span<const DeviceInfo> devices, const DeviceInfo * chosen)
{
    for (const DeviceInfo & device : devices)
        logging::fact(std::format("Graphics{}: {}, {}{}", &device == chosen ? ", chosen" : "", device.name,
            device.version >= VK_API_VERSION_1_1 ? describe(device) : "older than Vulkan 1.1",
            device.family == DeviceInfo::NO_FAMILY ? ", cannot show this window" : ""));
}
}
