#include "gpu/device.h"

#include <algorithm>
#include <format>
#include <string_view>
#include "system/system.h"

namespace desktop::gpu
{
namespace
{
constexpr const char * VALIDATION_LAYER = "VK_LAYER_KHRONOS_validation";
constexpr size_t MAX_MESSAGES = 20;

VKAPI_ATTR VkBool32 VKAPI_CALL onMessage(VkDebugUtilsMessageSeverityFlagBitsEXT, VkDebugUtilsMessageTypeFlagsEXT,
    const VkDebugUtilsMessengerCallbackDataEXT * data, void * user)
{
    auto & log = *static_cast<ValidationLog *>(user);
    const std::lock_guard lock(log.mutex);
    ++log.count;
    if (log.messages.size() < MAX_MESSAGES)
        log.messages.emplace_back(data->pMessage);
    return VK_FALSE;
}

bool hasValidationLayer()
{
    uint32_t count = 0;
    vkEnumerateInstanceLayerProperties(&count, nullptr);
    std::vector<VkLayerProperties> layers(count);
    vkEnumerateInstanceLayerProperties(&count, layers.data());
    return std::ranges::any_of(layers, [](const VkLayerProperties & layer) {
        return std::string_view(layer.layerName) == VALIDATION_LAYER;
    });
}

int rank(VkPhysicalDeviceType type)
{
    switch (type)
    {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return 3;
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return 2;
    case VK_PHYSICAL_DEVICE_TYPE_CPU: return 0;
    default: return 1;
    }
}

DeviceInfo describe(VkPhysicalDevice device, VkSurfaceKHR surface)
{
    DeviceInfo info{.handle = device};
    VkPhysicalDeviceProperties basic;
    vkGetPhysicalDeviceProperties(device, &basic);
    info.name = basic.deviceName;
    info.version = basic.apiVersion;
    info.type = basic.deviceType;
    if (info.version >= VK_API_VERSION_1_2)
    {
        VkPhysicalDeviceDriverProperties driver{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
        VkPhysicalDeviceIDProperties id{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES, .pNext = &driver};
        VkPhysicalDeviceProperties2 all{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &id};
        vkGetPhysicalDeviceProperties2(device, &all);
        info.driver = std::format("{} {}", driver.driverName, driver.driverInfo);
        std::ranges::copy(id.deviceUUID, info.uuid.begin());
    }

    uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(device, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(device, &count, families.data());
    for (uint32_t i = 0; i < count && info.family == DeviceInfo::NO_FAMILY; ++i)
    {
        VkBool32 can_show = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(device, i, surface, &can_show);
        if (can_show && families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)
            info.family = i;
    }

    vkEnumerateDeviceExtensionProperties(device, nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> extensions(count);
    vkEnumerateDeviceExtensionProperties(device, nullptr, &count, extensions.data());
    for (const VkExtensionProperties & extension : extensions)
        info.extensions.insert(extension.extensionName);
    return info;
}
}

bool isUsable(const DeviceInfo & device)
{
    return device.version >= VK_API_VERSION_1_2 && device.family != DeviceInfo::NO_FAMILY &&
        device.extensions.contains(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
}

const DeviceInfo * chooseDevice(std::span<const DeviceInfo> devices, const std::optional<DeviceUuid> & renderer)
{
    const DeviceInfo * best = nullptr;
    for (const DeviceInfo & device : devices)
    {
        if (!isUsable(device))
            continue;
        if (renderer && device.uuid == *renderer)
            return &device;
        if (!best || rank(device.type) > rank(best->type))
            best = &device;
    }
    return best;
}

Instance::Instance(std::vector<const char *> extensions, bool validation)
{
    if (volkInitialize() != VK_SUCCESS)
        throw Failure("the graphics driver does not support Vulkan");
    if (volkGetInstanceVersion() < VK_API_VERSION_1_2)
        throw Failure("the graphics driver is older than Vulkan 1.2");

    std::vector<const char *> layers;
    m_validating = validation && hasValidationLayer();
    if (m_validating)
    {
        layers.push_back(VALIDATION_LAYER);
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }

    const VkApplicationInfo application{.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "PixelLight",
        .apiVersion = VK_API_VERSION_1_2};
    const VkValidationFeatureEnableEXT enabled = VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT;
    const VkValidationFeaturesEXT features{.sType = VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT,
        .enabledValidationFeatureCount = 1,
        .pEnabledValidationFeatures = &enabled};
    VkDebugUtilsMessengerCreateInfoEXT messages{.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT,
        .pNext = &features,
        .messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT,
        .messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT,
        .pfnUserCallback = onMessage,
        .pUserData = &m_log};
    const VkInstanceCreateInfo info{.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pNext = m_validating ? &messages : nullptr,
        .pApplicationInfo = &application,
        .enabledLayerCount = uint32_t(layers.size()),
        .ppEnabledLayerNames = layers.data(),
        .enabledExtensionCount = uint32_t(extensions.size()),
        .ppEnabledExtensionNames = extensions.data()};
    check(vkCreateInstance(&info, nullptr, &m_instance), "starting Vulkan");
    volkLoadInstanceOnly(m_instance);
    messages.pNext = nullptr;
    if (m_validating)
        vkCreateDebugUtilsMessengerEXT(m_instance, &messages, nullptr, &m_messenger);
}

Instance::~Instance()
{
    if (m_messenger)
        vkDestroyDebugUtilsMessengerEXT(m_instance, m_messenger, nullptr);
    vkDestroyInstance(m_instance, nullptr);
}

std::vector<DeviceInfo> Instance::devices(VkSurfaceKHR surface) const
{
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(m_instance, &count, nullptr);
    std::vector<VkPhysicalDevice> handles(count);
    vkEnumeratePhysicalDevices(m_instance, &count, handles.data());
    std::vector<DeviceInfo> result;
    for (const VkPhysicalDevice handle : handles)
        result.push_back(describe(handle, surface));
    return result;
}

bool Instance::isValidating() const
{
    return m_validating;
}

ValidationLog & Instance::log()
{
    return m_log;
}

Device::Device(const Instance & instance, const DeviceInfo & info) :
    m_info(info)
{
    std::vector<const char *> extensions{VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    if (m_info.extensions.contains(system::MEMORY_EXTENSION))
        extensions.push_back(system::MEMORY_EXTENSION);

    const VkPhysicalDeviceVulkan12Features features{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
        .timelineSemaphore = VK_TRUE};
    const float priority = 1.0f;
    const VkDeviceQueueCreateInfo queue{.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = m_info.family,
        .queueCount = 1,
        .pQueuePriorities = &priority};
    const VkDeviceCreateInfo device_info{.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = &features,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &queue,
        .enabledExtensionCount = uint32_t(extensions.size()),
        .ppEnabledExtensionNames = extensions.data()};
    check(vkCreateDevice(m_info.handle, &device_info, nullptr, &m_device), "starting the graphics chip");
    volkLoadDevice(m_device);
    vkGetDeviceQueue(m_device, m_info.family, 0, &m_queue);

    const VkSemaphoreTypeCreateInfo type{.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO,
        .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE};
    const VkSemaphoreCreateInfo semaphore{.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, .pNext = &type};
    const VmaVulkanFunctions functions{.vkGetInstanceProcAddr = vkGetInstanceProcAddr,
        .vkGetDeviceProcAddr = vkGetDeviceProcAddr};
    const VmaAllocatorCreateInfo allocator{.physicalDevice = m_info.handle,
        .device = m_device,
        .preferredLargeHeapBlockSize = 32ull << 20,
        .pVulkanFunctions = &functions,
        .instance = instance,
        .vulkanApiVersion = VK_API_VERSION_1_2};
    if (vkCreateSemaphore(m_device, &semaphore, nullptr, &m_timeline) != VK_SUCCESS ||
        vmaCreateAllocator(&allocator, &m_allocator) != VK_SUCCESS)
    {
        vkDestroySemaphore(m_device, m_timeline, nullptr);
        vkDestroyDevice(m_device, nullptr);
        throw Failure("the graphics chip has not enough memory");
    }
}

Device::~Device()
{
    waitForAll();
    vmaDestroyAllocator(m_allocator);
    vkDestroySemaphore(m_device, m_timeline, nullptr);
    vkDestroyDevice(m_device, nullptr);
}

const DeviceInfo & Device::info() const
{
    return m_info;
}

VmaAllocator Device::allocator() const
{
    return m_allocator;
}

uint64_t Device::submit(VkSubmitInfo info)
{
    const std::lock_guard lock(m_queue_mutex);
    std::vector<VkSemaphore> signals(info.pSignalSemaphores, info.pSignalSemaphores + info.signalSemaphoreCount);
    signals.push_back(m_timeline);
    std::vector<uint64_t> values(signals.size(), 0);
    values.back() = m_last + 1;
    const std::vector<uint64_t> wait_values(info.waitSemaphoreCount, 0);
    const VkTimelineSemaphoreSubmitInfo timeline{.sType = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO,
        .waitSemaphoreValueCount = uint32_t(wait_values.size()),
        .pWaitSemaphoreValues = wait_values.data(),
        .signalSemaphoreValueCount = uint32_t(values.size()),
        .pSignalSemaphoreValues = values.data()};
    info.pNext = &timeline;
    info.signalSemaphoreCount = uint32_t(signals.size());
    info.pSignalSemaphores = signals.data();
    check(vkQueueSubmit(m_queue, 1, &info, nullptr), "drawing");
    return ++m_last;
}

VkResult Device::present(const VkPresentInfoKHR & info)
{
    const std::lock_guard lock(m_queue_mutex);
    return vkQueuePresentKHR(m_queue, &info);
}

uint64_t Device::finished() const
{
    uint64_t value = 0;
    vkGetSemaphoreCounterValue(m_device, m_timeline, &value);
    return value;
}

void Device::wait(uint64_t number) const
{
    const VkSemaphoreWaitInfo info{.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO,
        .semaphoreCount = 1,
        .pSemaphores = &m_timeline,
        .pValues = &number};
    check(vkWaitSemaphores(m_device, &info, UINT64_MAX), "waiting for the graphics chip");
}

void Device::waitForAll()
{
    const std::lock_guard lock(m_queue_mutex);
    vkQueueWaitIdle(m_queue);
}

void Device::run(const std::function<void(VkCommandBuffer)> & record)
{
    const VkCommandPoolCreateInfo pool_info{.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT,
        .queueFamilyIndex = m_info.family};
    const auto pool = create<OwnedCommandPool>(m_device, vkCreateCommandPool, pool_info, "creating commands");
    const VkCommandBufferAllocateInfo buffer_info{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool = pool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
        .commandBufferCount = 1};
    VkCommandBuffer commands = nullptr;
    check(vkAllocateCommandBuffers(m_device, &buffer_info, &commands), "creating commands");
    const VkCommandBufferBeginInfo begin{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    check(vkBeginCommandBuffer(commands, &begin), "recording commands");
    record(commands);
    check(vkEndCommandBuffer(commands), "recording commands");
    wait(submit({.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &commands}));
}

uint32_t Device::memoryType(uint32_t allowed, VkMemoryPropertyFlags wanted) const
{
    VkPhysicalDeviceMemoryProperties memory;
    vkGetPhysicalDeviceMemoryProperties(m_info.handle, &memory);
    for (uint32_t i = 0; i < memory.memoryTypeCount; ++i)
        if (allowed & (1u << i) && (memory.memoryTypes[i].propertyFlags & wanted) == wanted)
            return i;
    throw Failure("the graphics chip has no suitable memory");
}
}
