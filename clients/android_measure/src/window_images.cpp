#include <window_images.h>

#include <algorithm>
#include <format>
#include <stdexcept>
#include <vector>
#include <volk.h>

namespace measure
{
namespace
{
const size_t IMAGES = 3;

void check(VkResult result, const char * action)
{
    if (result != VK_SUCCESS)
        throw std::runtime_error(std::format("{} failed with the Vulkan error {}", action, int(result)));
}

VkInstance instance()
{
    static const VkInstance created = [] {
        check(volkInitialize(), "loading Vulkan");
        const VkApplicationInfo application{.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_2};
        const VkInstanceCreateInfo info{.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &application};
        VkInstance result = nullptr;
        check(vkCreateInstance(&info, nullptr, &result), "starting Vulkan");
        volkLoadInstance(result);
        return result;
    }();
    return created;
}

VkPhysicalDevice usableDevice()
{
    uint32_t count = 0;
    check(vkEnumeratePhysicalDevices(instance(), &count, nullptr), "listing the graphics chips");
    std::vector<VkPhysicalDevice> devices(count);
    check(vkEnumeratePhysicalDevices(instance(), &count, devices.data()), "listing the graphics chips");
    const auto usable = std::ranges::find_if(devices, [](VkPhysicalDevice device) {
        return napalm::vulkan::describeDevice(device).missing.empty();
    });
    if (usable == devices.end())
        throw std::runtime_error("no graphics chip can run the kernels");
    return *usable;
}
}

class Device
{
public:
    Device()
    {
        shared.instance = instance();
        shared.physical = usableDevice();
        shared.family = napalm::vulkan::computeFamily(shared.physical);
        shared.borrows_memory = napalm::vulkan::canBorrowMemory(shared.physical);
        const napalm::vulkan::KernelFeatures features(shared.physical);
        std::vector<const char *> extensions(features.extensions.begin(), features.extensions.end());
        if (shared.borrows_memory)
            extensions.push_back(napalm::vulkan::BORROWING_EXTENSION);
        const float priority = 1.0f;
        const VkDeviceQueueCreateInfo queue{.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = shared.family,
            .queueCount = 1, .pQueuePriorities = &priority};
        const VkDeviceCreateInfo info{.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &features.basic,
            .queueCreateInfoCount = 1, .pQueueCreateInfos = &queue, .enabledExtensionCount = uint32_t(extensions.size()),
            .ppEnabledExtensionNames = extensions.data()};
        check(vkCreateDevice(shared.physical, &info, nullptr, &shared.device), "opening the graphics chip");
        volkLoadDeviceTable(&vk, shared.device);
        vk.vkGetDeviceQueue(shared.device, shared.family, 0, &shared.queue);
    }
    ~Device() { vk.vkDestroyDevice(shared.device, nullptr); }
    Device(const Device &) = delete;
    Device & operator=(const Device &) = delete;

    napalm::vulkan::SharedDevice shared;
    VolkDeviceTable vk{};
};

namespace
{
class PooledImage : public render::WindowImage
{
public:
    PooledImage(std::shared_ptr<Device> device, model::Size size) : m_device(std::move(device)), m_size(size)
    {
        const VkDevice owner = m_device->shared.device;
        const VkImageCreateInfo info{.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
            .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = {uint32_t(size.width), uint32_t(size.height), 1}, .mipLevels = 1,
            .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT};
        check(m_device->vk.vkCreateImage(owner, &info, nullptr, &m_image), "making an image");
        VkMemoryRequirements needs;
        m_device->vk.vkGetImageMemoryRequirements(owner, m_image, &needs);
        VkPhysicalDeviceMemoryProperties memory;
        vkGetPhysicalDeviceMemoryProperties(m_device->shared.physical, &memory);
        uint32_t type = 0;
        while (!(needs.memoryTypeBits & 1u << type) || !(memory.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT))
            if (++type == memory.memoryTypeCount)
                throw std::runtime_error("no memory for an image");
        const VkMemoryAllocateInfo allocation{.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = needs.size,
            .memoryTypeIndex = type};
        check(m_device->vk.vkAllocateMemory(owner, &allocation, nullptr, &m_memory), "reserving an image");
        check(m_device->vk.vkBindImageMemory(owner, m_image, m_memory, 0), "making an image");
        const VkImageViewCreateInfo view{.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = m_image,
            .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = info.format, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        check(m_device->vk.vkCreateImageView(owner, &view, nullptr, &m_view), "making an image");
    }
    ~PooledImage() override
    {
        m_device->vk.vkDestroyImageView(m_device->shared.device, m_view, nullptr);
        m_device->vk.vkDestroyImage(m_device->shared.device, m_image, nullptr);
        m_device->vk.vkFreeMemory(m_device->shared.device, m_memory, nullptr);
    }

    model::Size size() const { return m_size; }
    VkImage image() const override { return m_image; }
    VkImageView view() const override { return m_view; }
private:
    const std::shared_ptr<Device> m_device;
    const model::Size m_size;
    VkImage m_image = nullptr;
    VkDeviceMemory m_memory = nullptr;
    VkImageView m_view = nullptr;
};
}

WindowImages::WindowImages() : m_device(std::make_shared<Device>())
{
}

WindowImages::~WindowImages() = default;

const napalm::vulkan::SharedDevice & WindowImages::device() const
{
    return m_device->shared;
}

std::shared_ptr<render::WindowImage> WindowImages::take(model::Size size)
{
    std::erase_if(m_images, [&](const std::shared_ptr<render::WindowImage> & image) {
        return image.use_count() == 1 && static_cast<const PooledImage &>(*image).size() != size;
    });
    const auto free = std::ranges::find_if(m_images, [&](const std::shared_ptr<render::WindowImage> & image) {
        return image.use_count() == 1;
    });
    if (free != m_images.end())
        return *free;
    if (m_images.size() >= IMAGES)
        throw std::runtime_error("nobody has given a picture back");
    return m_images.emplace_back(std::make_shared<PooledImage>(m_device, size));
}
}
