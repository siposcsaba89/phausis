#pragma once

#include <stdexcept>
#include <utility>
#include <volk.h>

namespace desktop::gpu
{
/// Used inside this folder only. Graphics turns it into a result.
class Failure : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

/// The window has to be opened again for drawing.
class SurfaceLost : public Failure
{
public:
    using Failure::Failure;
};

void check(VkResult result, const char * action);

/// A Vulkan object that is destroyed with its owner.
template <typename T, auto * DESTROY>
class Owned
{
public:
    Owned() = default;
    Owned(VkDevice device, T object) : m_device(device), m_object(object) {}
    Owned(Owned && other) noexcept :
        m_device(std::exchange(other.m_device, nullptr)), m_object(std::exchange(other.m_object, nullptr))
    {
    }
    Owned & operator=(Owned && other) noexcept
    {
        std::swap(m_device, other.m_device);
        std::swap(m_object, other.m_object);
        return *this;
    }
    ~Owned()
    {
        if (m_object)
            (*DESTROY)(m_device, m_object, nullptr);
    }

    operator T() const { return m_object; }
    const T * address() const { return &m_object; }
private:
    VkDevice m_device = nullptr;
    T m_object = nullptr;
};

using OwnedCommandPool = Owned<VkCommandPool, &vkDestroyCommandPool>;
using OwnedDescriptorPool = Owned<VkDescriptorPool, &vkDestroyDescriptorPool>;
using OwnedFramebuffer = Owned<VkFramebuffer, &vkDestroyFramebuffer>;
using OwnedImage = Owned<VkImage, &vkDestroyImage>;
using OwnedImageView = Owned<VkImageView, &vkDestroyImageView>;
using OwnedMemory = Owned<VkDeviceMemory, &vkFreeMemory>;
using OwnedPipeline = Owned<VkPipeline, &vkDestroyPipeline>;
using OwnedPipelineLayout = Owned<VkPipelineLayout, &vkDestroyPipelineLayout>;
using OwnedRenderPass = Owned<VkRenderPass, &vkDestroyRenderPass>;
using OwnedSampler = Owned<VkSampler, &vkDestroySampler>;
using OwnedSemaphore = Owned<VkSemaphore, &vkDestroySemaphore>;
using OwnedSetLayout = Owned<VkDescriptorSetLayout, &vkDestroyDescriptorSetLayout>;
using OwnedShader = Owned<VkShaderModule, &vkDestroyShaderModule>;
using OwnedSwapchain = Owned<VkSwapchainKHR, &vkDestroySwapchainKHR>;

template <typename OwnedObject, typename Create, typename Info>
OwnedObject create(VkDevice device, Create function, const Info & info, const char * action)
{
    std::remove_cvref_t<decltype(*std::declval<OwnedObject>().address())> object = nullptr;
    check(function(device, &info, nullptr, &object), action);
    return {device, object};
}

VkImageMemoryBarrier imageBarrier(VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags source,
    VkAccessFlags target, uint32_t from_family = VK_QUEUE_FAMILY_IGNORED,
    uint32_t to_family = VK_QUEUE_FAMILY_IGNORED);
void imageBarrier(VkCommandBuffer commands, VkPipelineStageFlags from, VkPipelineStageFlags to,
    const VkImageMemoryBarrier & barrier);
VkImageViewCreateInfo viewInfo(VkImage image, VkFormat format);
}
