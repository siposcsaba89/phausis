#include "gpu/device.h"

#include <algorithm>
#include <array>
#include <format>
#include <iterator>
#include <string_view>
#include <tuple>
#include <utility>
#include <SDL3/SDL_stdinc.h>
#include <model/program_name.h>
#include <napalm/napalm.h>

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

std::tuple<bool, bool, int> rank(const DeviceInfo & device, bool saves_energy)
{
    const auto speed = [&] {
        switch (device.type)
        {
        case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return 3;
        case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return saves_energy ? 4 : 2;
        case VK_PHYSICAL_DEVICE_TYPE_CPU: return 0;
        default: return 1;
        }
    };
    return {device.runs_kernels, device.version >= VK_API_VERSION_1_2, speed()};
}

bool isChoice(const DeviceInfo & device)
{
    return isUsable(device) && device.runs_kernels && !device.id.empty();
}

DeviceInfo describe(VkPhysicalDevice device, VkSurfaceKHR surface)
{
    DeviceInfo info{.handle = device};
    VkPhysicalDeviceProperties basic;
    vkGetPhysicalDeviceProperties(device, &basic);
    info.name = basic.deviceName;
    info.version = basic.apiVersion;
    info.type = basic.deviceType;
    if (info.version >= VK_API_VERSION_1_1)
    {
        VkPhysicalDeviceIDProperties ids{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
        VkPhysicalDeviceDriverProperties driver{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES, .pNext = &ids};
        const bool names_driver = info.version >= VK_API_VERSION_1_2 ||
            napalm::vulkan::hasExtension(device, VK_KHR_DRIVER_PROPERTIES_EXTENSION_NAME);
        VkPhysicalDeviceProperties2 all{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,
            .pNext = names_driver ? static_cast<void *>(&driver) : &ids};
        vkGetPhysicalDeviceProperties2(device, &all);
        info.driver = std::format("{} {}", std::string_view(driver.driverName), std::string_view(driver.driverInfo));
        for (const uint8_t byte : ids.deviceUUID)
            info.id += std::format("{:02x}", byte);
        info.runs_kernels = napalm::vulkan::describeDevice(device).missing.empty();
        info.kernel_family = napalm::vulkan::computeFamily(device);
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
    const bool has_timelines = device.version >= VK_API_VERSION_1_2 ||
        (device.version >= VK_API_VERSION_1_1 && device.extensions.contains(VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME));
    return has_timelines && device.family != DeviceInfo::NO_FAMILY &&
        device.extensions.contains(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
}

std::vector<DeviceInfo> choicesOf(std::span<const DeviceInfo> devices)
{
    std::vector<DeviceInfo> choices;
    std::ranges::copy_if(devices, std::back_inserter(choices), isChoice);
    return choices;
}

const DeviceInfo * chooseDevice(std::span<const DeviceInfo> devices, std::string_view wanted, bool saves_energy)
{
    const std::string name(wanted);
    if (!wanted.empty())
        for (const DeviceInfo & device : devices)
            if (isChoice(device) && (device.id == wanted || SDL_strcasestr(device.name.c_str(), name.c_str())))
                return &device;
    const DeviceInfo * best = nullptr;
    for (const DeviceInfo & device : devices)
    {
        if (!isUsable(device))
            continue;
        if (!best || rank(device, saves_energy) > rank(*best, saves_energy))
            best = &device;
    }
    return best;
}

Instance::Instance(std::vector<const char *> extensions, bool validation)
{
    if (volkInitialize() != VK_SUCCESS)
        throw Failure("the graphics driver does not support Vulkan");
    if (volkGetInstanceVersion() < VK_API_VERSION_1_1)
        throw Failure("the graphics driver is older than Vulkan 1.1");

    std::vector<const char *> layers;
    m_validating = validation && hasValidationLayer();
    if (m_validating)
    {
        layers.push_back(VALIDATION_LAYER);
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }

    const VkApplicationInfo application{.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = model::PROGRAM_NAME,
        .apiVersion = VK_API_VERSION_1_2};
    const VkValidationFeatureEnableEXT enabled = VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT;
    const VkValidationFeaturesEXT features{.sType = VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT,
        .enabledValidationFeatureCount = 1,
        .pEnabledValidationFeatures = &enabled};
    VkDebugUtilsMessengerCreateInfoEXT messages{.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT,
        .pNext = &features,
        .messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT |
            VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT,
        .messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT,
        .pfnUserCallback = onMessage,
        .pUserData = m_log.get()};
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

void Instance::shareFunctionsWithKernels() const
{
    napalm::listDevices("Vulkan"); // creates its only instance
    volkLoadInstanceOnly(m_instance);
}

bool Instance::isValidating() const
{
    return m_validating;
}

std::shared_ptr<ValidationLog> Instance::log() const
{
    return m_log;
}

Device::Device(const Instance & instance, const DeviceInfo & info) :
    m_info(info)
{
    std::vector extensions{VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    const bool borrows_memory = m_info.runs_kernels && napalm::vulkan::canBorrowMemory(m_info.handle);
    if (borrows_memory)
        extensions.push_back(napalm::vulkan::BORROWING_EXTENSION);
    const VkPhysicalDeviceVulkan12Features only_window{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES,
        .timelineSemaphore = VK_TRUE};
    napalm::vulkan::KernelFeatures with_kernels(m_info.handle);
    with_kernels.version_1_2.timelineSemaphore = VK_TRUE;
    VkPhysicalDeviceTimelineSemaphoreFeatures timelines{
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES,
        .timelineSemaphore = VK_TRUE};
    const bool is_1_1 = m_info.version < VK_API_VERSION_1_2;
    if (is_1_1)
    {
        extensions.push_back(VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME);
        with_kernels.integers_8.pNext = &timelines;
    }
    if (m_info.runs_kernels)
        extensions.insert(extensions.end(), with_kernels.extensions.begin(), with_kernels.extensions.end());
    const void * window_features = is_1_1 ? static_cast<const void *>(&timelines) : &only_window;
    const float priority = 1.0f;
    std::vector<VkDeviceQueueCreateInfo> queues;
    for (const uint32_t family : std::set{m_info.family, m_info.runs_kernels ? m_info.kernel_family : m_info.family})
        queues.push_back({.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
            .queueFamilyIndex = family,
            .queueCount = 1,
            .pQueuePriorities = &priority});
    const VkDeviceCreateInfo device_info{.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .pNext = m_info.runs_kernels ? &with_kernels.basic : window_features,
        .queueCreateInfoCount = uint32_t(queues.size()),
        .pQueueCreateInfos = queues.data(),
        .enabledExtensionCount = uint32_t(extensions.size()),
        .ppEnabledExtensionNames = extensions.data()};
    check(vkCreateDevice(m_info.handle, &device_info, nullptr, &m_device), "starting the graphics chip");
    volkLoadDevice(m_device);
    if (is_1_1)
    {
        vkGetSemaphoreCounterValue = vkGetSemaphoreCounterValueKHR;
        vkWaitSemaphores = vkWaitSemaphoresKHR;
    }
    vkGetDeviceQueue(m_device, m_info.family, 0, &m_queue);
    if (m_info.runs_kernels)
    {
        m_for_kernels = {.instance = instance,
            .physical = m_info.handle,
            .device = m_device,
            .family = m_info.kernel_family,
            .queue_mutex = m_info.kernel_family == m_info.family ? &m_queue_mutex : nullptr,
            .borrows_memory = borrows_memory};
        vkGetDeviceQueue(m_device, m_info.kernel_family, 0, &m_for_kernels.queue);
    }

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
        .vulkanApiVersion = is_1_1 ? VK_API_VERSION_1_1 : VK_API_VERSION_1_2};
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

const napalm::vulkan::SharedDevice & Device::forKernels() const
{
    return m_for_kernels;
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
}
