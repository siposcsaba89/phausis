#include "gpu/picture_display.h"

#include <algorithm>
#include <cstring>

namespace desktop::gpu
{
namespace
{
constexpr float SHARPER = -0.5f;
}

PictureDisplay::PictureDisplay(Device & device, UiRenderer & renderer) :
    m_device(device), m_renderer(renderer)
{
    for (Copy & copy : m_copies)
        copy.set = m_renderer.createPictureSet();
    for (DisplaySet & display : m_display_sets)
        display.set = m_renderer.createPictureSet();
    for (PhotoSet & photo : m_photo_sets)
        photo.set = m_renderer.createPictureSet();
    const VkSamplerCreateInfo sampler{.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_LINEAR,
        .minFilter = VK_FILTER_LINEAR,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .mipLodBias = SHARPER,
        .maxLod = VK_LOD_CLAMP_NONE};
    m_sampler = create<OwnedSampler>(m_device, vkCreateSampler, sampler, "creating a sampler");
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
    m_next.reset();
    m_next_photo.reset();
}

void PictureDisplay::show(std::shared_ptr<DisplayPicture> picture)
{
    m_next = std::move(picture);
    m_next_copy = nullptr;
    m_next_photo.reset();
}

void PictureDisplay::show(std::shared_ptr<PhotoTexture> photo)
{
    m_next_photo = std::move(photo);
    m_next_copy = nullptr;
    m_next.reset();
}

const UiTexture & PictureDisplay::texture() const
{
    return m_texture;
}

void PictureDisplay::markClipping(bool mark)
{
    m_texture.marks_clipping = mark;
}

void PictureDisplay::record(VkCommandBuffer commands)
{
    if (m_next_copy)
    {
        m_shown.reset();
        dropPhoto();
        recordCopy(commands, *m_next_copy);
        m_shown_copy = std::exchange(m_next_copy, nullptr);
        m_texture.set = m_shown_copy->set;
    }
    else if (m_next)
    {
        m_shown_copy = nullptr;
        dropPhoto();
        m_shown = std::move(m_next);
        // the kernels ran on another queue, but they have finished
        imageBarrier(commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            imageBarrier(m_shown->image(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT));
        DisplaySet & display = m_display_sets[m_shown->index()];
        if (display.generation != m_shown->generation())
        {
            m_renderer.pointPictureSet(display.set, m_shown->view());
            display.generation = m_shown->generation();
        }
        m_texture.set = display.set;
    }
    else if (m_next_photo)
    {
        m_shown_copy = nullptr;
        m_shown.reset();
        showPhoto(std::move(m_next_photo));
    }
}

void PictureDisplay::showPhoto(std::shared_ptr<PhotoTexture> photo)
{
    dropPhoto();
    m_shown_set = &*std::ranges::min_element(m_photo_sets, {}, &PhotoSet::last_use);
    m_device.wait(m_shown_set->last_use);
    m_renderer.pointPictureSet(m_shown_set->set, photo->view(), m_sampler);
    m_texture.set = m_shown_set->set;
    m_shown_photo = std::move(photo);
}

void PictureDisplay::dropPhoto()
{
    if (m_shown_photo)
        m_renderer.retire([photo = std::exchange(m_shown_photo, nullptr)] {});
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

void PictureDisplay::frameSubmitted(uint64_t number)
{
    if (m_shown_copy)
        m_shown_copy->last_use = number;
    if (m_shown)
        m_shown->usedUntil(number);
    if (m_shown_photo)
        m_shown_set->last_use = number;
}
}
