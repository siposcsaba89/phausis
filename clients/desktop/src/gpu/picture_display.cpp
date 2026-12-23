#include "gpu/picture_display.h"

#include <algorithm>
#include <cstring>

namespace desktop::gpu
{
PictureDisplay::PictureDisplay(Device & device, UiRenderer & renderer) :
    m_device(device), m_renderer(renderer)
{
    for (Copy & copy : m_copies)
        copy.set = m_renderer.createPictureSet();
    for (Shared & shared : m_shared)
        shared.set = m_renderer.createPictureSet();
}

void PictureDisplay::show(const model::Image & picture)
{
    const size_t bytes = size_t(picture.size.width) * size_t(picture.size.height) * 4;
    if (picture.format != model::OutputFormat::Rgba8 || bytes == 0 || picture.pixels.size() != bytes)
        throw Failure("the picture has an unexpected format");
    Copy * copy = m_next_copy;
    if (!copy)
    {
        for (Copy & candidate : m_copies)
            if (&candidate != m_shown_copy && (!copy || candidate.last_use < copy->last_use))
                copy = &candidate;
        m_device.wait(copy->last_use);
    }
    m_next_copy = nullptr;
    if (copy->size != picture.size)
    {
        copy->size = {};
        copy->image = Image(m_device, m_device.allocator(), imageInfo(VK_FORMAT_R8G8B8A8_UNORM,
            {uint32_t(picture.size.width), uint32_t(picture.size.height)},
            VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT));
        copy->staging = Buffer(m_device.allocator(), bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        m_renderer.pointPictureSet(copy->set, copy->image.view());
        copy->size = picture.size;
    }
    std::memcpy(copy->staging.data(), picture.pixels.data(), bytes);
    copy->staging.flush();
    m_next_copy = copy;
    m_next_shared.reset();
}

void PictureDisplay::show(std::shared_ptr<SharedPicture> picture)
{
    m_next_shared = std::move(picture);
    m_next_copy = nullptr;
}

const UiTexture & PictureDisplay::texture() const
{
    return m_texture;
}

void PictureDisplay::record(VkCommandBuffer commands)
{
    if (m_next_copy)
    {
        leaveShared(commands);
        recordCopy(commands, *m_next_copy);
        m_shown_copy = std::exchange(m_next_copy, nullptr);
        m_texture.set = m_shown_copy->set;
    }
    else if (m_next_shared)
    {
        leaveShared(commands);
        m_shown_copy = nullptr;
        m_shown_shared = std::move(m_next_shared);
        imageBarrier(commands, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            imageBarrier(m_shown_shared->image(), VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                0, VK_ACCESS_SHADER_READ_BIT, VK_QUEUE_FAMILY_EXTERNAL, m_device.info().family));
        Shared & shared = m_shared[m_shown_shared->index()];
        if (shared.generation != m_shown_shared->generation())
        {
            m_renderer.pointPictureSet(shared.set, m_shown_shared->view());
            shared.generation = m_shown_shared->generation();
        }
        m_texture.set = shared.set;
    }
}

void PictureDisplay::recordCopy(VkCommandBuffer commands, Copy & copy)
{
    imageBarrier(commands, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
        imageBarrier(copy.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
            VK_ACCESS_TRANSFER_WRITE_BIT));
    const VkBufferImageCopy region{.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .imageExtent = {uint32_t(copy.size.width), uint32_t(copy.size.height), 1}};
    vkCmdCopyBufferToImage(commands, copy.staging, copy.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    imageBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
        imageBarrier(copy.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
            VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT));
}

void PictureDisplay::leaveShared(VkCommandBuffer commands)
{
    if (!m_shown_shared)
        return;
    imageBarrier(commands, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
        imageBarrier(m_shown_shared->image(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL, 0, 0,
            m_device.info().family, VK_QUEUE_FAMILY_EXTERNAL));
    m_leaving = std::move(m_shown_shared);
}

void PictureDisplay::frameSubmitted(uint64_t number)
{
    if (m_shown_copy)
        m_shown_copy->last_use = number;
    if (m_leaving)
        m_leaving->usedUntil(number);
    m_leaving.reset();
}
}
