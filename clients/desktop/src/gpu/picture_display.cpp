#include "gpu/picture_display.h"

#include <algorithm>
#include <cstring>
#include <ranges>

namespace desktop::gpu
{
namespace
{
constexpr float SHARPER = -0.5f;
}

PictureDisplay::PictureDisplay(Device & device, UiRenderer & renderer) :
    m_device(device), m_renderer(renderer)
{
    for (Side & side : m_sides)
        for (Copy & copy : side.copies)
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

void PictureDisplay::show(const model::Image & picture, PictureSide wanted)
{
    const size_t bytes = size_t(picture.size.width) * size_t(picture.size.height) * 4;
    if (picture.format != model::OutputFormat::Rgba8 || bytes == 0 || picture.pixels.size() != bytes)
        throw Failure("the picture has an unexpected format");
    Side & side = sideOf(wanted);
    Copy * copy = side.next_copy;
    if (!copy)
    {
        for (Copy & candidate : side.copies)
            if (&candidate != side.shown_copy && (!copy || candidate.last_use < copy->last_use))
                copy = &candidate;
        m_device.wait(copy->last_use);
    }
    side.next_copy = nullptr;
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
    side.next_copy = copy;
    side.next.reset();
    side.next_photo.reset();
}

void PictureDisplay::show(std::shared_ptr<DisplayPicture> picture, PictureSide side)
{
    sideOf(side).next = std::move(picture);
    sideOf(side).next_copy = nullptr;
    sideOf(side).next_photo.reset();
}

void PictureDisplay::show(std::shared_ptr<PhotoTexture> photo, PictureSide side)
{
    sideOf(side).next_photo = std::move(photo);
    sideOf(side).next_copy = nullptr;
    sideOf(side).next.reset();
}

void PictureDisplay::hide(PictureSide hidden)
{
    Side & side = sideOf(hidden);
    side.shown.reset();
    side.next.reset();
    dropPhoto(side);
    side.next_photo.reset();
    side.shown_copy = side.next_copy = nullptr;
    side.texture.set = nullptr;
    for (Copy & copy : side.copies)
        if (copy.size != model::Size())
        {
            m_device.wait(copy.last_use);
            copy.size = {};
            copy.image = {};
            copy.staging = {};
        }
}

const UiTexture & PictureDisplay::texture(PictureSide side) const
{
    return m_sides[size_t(side)].texture;
}

void PictureDisplay::markClipping(bool mark)
{
    for (const PictureSide side : {PictureSide::Edited, PictureSide::Before, PictureSide::Map})
        sideOf(side).texture.marks_clipping = mark;
}

PictureDisplay::Side & PictureDisplay::sideOf(PictureSide side)
{
    return m_sides[size_t(side)];
}

void PictureDisplay::record(VkCommandBuffer commands)
{
    for (Side & side : m_sides)
        record(commands, side);
}

void PictureDisplay::record(VkCommandBuffer commands, Side & side)
{
    if (side.next_copy)
    {
        side.shown.reset();
        dropPhoto(side);
        recordCopy(commands, *side.next_copy);
        side.shown_copy = std::exchange(side.next_copy, nullptr);
        side.texture.set = side.shown_copy->set;
    }
    else if (side.next)
    {
        side.shown_copy = nullptr;
        dropPhoto(side);
        side.shown = std::move(side.next);
        // the kernels ran on another queue, but they have finished
        imageBarrier(commands, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
            imageBarrier(side.shown->image(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT));
        DisplaySet & display = m_display_sets[side.shown->index()];
        if (display.generation != side.shown->generation())
        {
            m_renderer.pointPictureSet(display.set, side.shown->view());
            display.generation = side.shown->generation();
        }
        side.texture.set = display.set;
    }
    else if (side.next_photo)
    {
        side.shown_copy = nullptr;
        side.shown.reset();
        showPhoto(side, std::move(side.next_photo));
    }
}

void PictureDisplay::showPhoto(Side & side, std::shared_ptr<PhotoTexture> photo)
{
    dropPhoto(side);
    const auto is_free = [this](const PhotoSet & set) {
        return std::ranges::none_of(m_sides, [&](const Side & other) { return other.shown_photo && other.shown_set == &set; });
    };
    auto free = m_photo_sets | std::views::filter(is_free);
    side.shown_set = &*std::ranges::min_element(free, {}, &PhotoSet::last_use);
    m_device.wait(side.shown_set->last_use);
    m_renderer.pointPictureSet(side.shown_set->set, photo->view(), m_sampler);
    side.texture.set = side.shown_set->set;
    side.shown_photo = std::move(photo);
}

void PictureDisplay::dropPhoto(Side & side)
{
    if (side.shown_photo)
        m_renderer.retire([photo = std::exchange(side.shown_photo, nullptr)] {});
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
    for (Side & side : m_sides)
    {
        if (side.shown_copy)
            side.shown_copy->last_use = number;
        if (side.shown)
            side.shown->usedUntil(number);
        if (side.shown_photo)
            side.shown_set->last_use = number;
    }
}
}
