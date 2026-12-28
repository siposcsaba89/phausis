#include <gpu/free_memory.h>

#include <algorithm>
#include <system/system.h>

namespace desktop::gpu
{
namespace
{
constexpr uint64_t GUESSED_SHARE = 4; /// one part of so many is free when the driver does not tell
}

MemoryState memoryOf(const DeviceInfo & device)
{
    VkPhysicalDeviceMemoryBudgetPropertiesEXT budget{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
    const bool is_told = device.extensions.contains(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);
    VkPhysicalDeviceMemoryProperties2 properties{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2,
        .pNext = is_told ? &budget : nullptr};
    vkGetPhysicalDeviceMemoryProperties2(device.handle, &properties);
    const VkPhysicalDeviceMemoryProperties & memory = properties.memoryProperties;
    MemoryState state;
    uint64_t largest = 0;
    for (uint32_t i = 0; i < memory.memoryHeapCount; ++i)
    {
        const VkMemoryHeap & heap = memory.memoryHeaps[i];
        if (!(heap.flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) || heap.size <= largest)
            continue;
        largest = heap.size;
        const uint64_t limit = budget.heapBudget[i], used = budget.heapUsage[i];
        state = is_told ? MemoryState{limit > used ? limit - used : 0, used} : MemoryState{heap.size / GUESSED_SHARE, 0};
    }
    if (const std::optional<uint64_t> spare = system::spareMemory())
        state.free = std::min(state.free, *spare);
    return state;
}
}
