#include "gpu/thumbnail_atlas.h"

#include <algorithm>
#include <memory>
#include <set>

namespace desktop::gpu
{
namespace
{
constexpr int BORDER = 2; /// repeats the edge, for the filter. Even, because of the half size
constexpr int SLOT = ThumbnailAtlas::LARGEST_SIDE + 2 * BORDER;
constexpr int SLOTS_IN_ROW = 6;
constexpr int PAGE = SLOT * SLOTS_IN_ROW;
constexpr uint32_t LEVELS = 2;
constexpr float SHARPER = -0.5f;

size_t bytesWithBorder(model::Size size, int border)
{
    return size_t(size.width + 2 * border) * size_t(size.height + 2 * border) * 4;
}

void copyWithBorder(const model::Image & image, int border, std::byte * out)
{
    for (int y = -border; y < image.size.height + border; ++y)
    {
        const std::byte * row = image.pixels.data() +
            size_t(std::clamp(y, 0, image.size.height - 1)) * image.size.width * 3;
        for (int x = -border; x < image.size.width + border; ++x, out += 4)
        {
            std::copy_n(row + std::clamp(x, 0, image.size.width - 1) * 3, 3, out);
            out[3] = std::byte(255);
        }
    }
}

VkOffset2D originOf(int slot)
{
    return {slot % SLOTS_IN_ROW * SLOT, slot / SLOTS_IN_ROW * SLOT};
}

void changeLayout(VkCommandBuffer commands, VkImage image, VkImageLayout from, VkImageLayout to)
{
    const bool before = to == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    VkImageMemoryBarrier barrier = imageBarrier(image, from, to, before ? 0 : VK_ACCESS_TRANSFER_WRITE_BIT,
        before ? VK_ACCESS_TRANSFER_WRITE_BIT : VK_ACCESS_SHADER_READ_BIT);
    barrier.subresourceRange.levelCount = LEVELS;
    imageBarrier(commands, before ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_TRANSFER_BIT,
        before ? VK_PIPELINE_STAGE_TRANSFER_BIT : VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, barrier);
}
}

ThumbnailAtlas::ThumbnailAtlas(Device & device, UiRenderer & renderer) :
    m_device(device), m_renderer(renderer)
{
    const VkSamplerCreateInfo sampler{.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_LINEAR,
        .minFilter = VK_FILTER_LINEAR,
        .mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .mipLodBias = SHARPER,
        .maxLod = float(LEVELS - 1)};
    m_sampler = create<OwnedSampler>(m_device, vkCreateSampler, sampler, "creating a sampler");
}

ThumbnailAtlas::Place ThumbnailAtlas::add(model::Image full, model::Image half)
{
    Place place;
    for (; place.page < int(m_pages.size()); ++place.page)
    {
        const std::vector<bool> & used = m_pages[size_t(place.page)].used;
        place.slot = int(std::ranges::find(used, false) - used.begin());
        if (place.slot < int(used.size()))
            break;
    }
    if (place.page == int(m_pages.size()))
    {
        m_pages.emplace_back().used.resize(size_t(SLOTS_IN_ROW) * SLOTS_IN_ROW);
        place.slot = 0;
    }
    m_pages[size_t(place.page)].used[size_t(place.slot)] = true;
    m_waiting.push_back({place, std::move(full), std::move(half)});
    return place;
}

void ThumbnailAtlas::remove(Place place)
{
    m_pages[size_t(place.page)].used[size_t(place.slot)] = false;
    std::erase_if(m_waiting, [&](const Waiting & waiting) { return waiting.place == place; });
}

const UiTexture & ThumbnailAtlas::texture(int page) const
{
    return m_pages[size_t(page)].texture;
}

model::Rect ThumbnailAtlas::area(Place place, model::Size size) const
{
    const VkOffset2D origin = originOf(place.slot);
    return {float(origin.x + BORDER) / PAGE, float(origin.y + BORDER) / PAGE, float(size.width) / PAGE,
            float(size.height) / PAGE};
}

void ThumbnailAtlas::prepare(Page & page)
{
    if (page.texture.set)
        return;
    VkImageCreateInfo info = imageInfo(VK_FORMAT_R8G8B8A8_UNORM, {uint32_t(PAGE), uint32_t(PAGE)},
        VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    info.mipLevels = LEVELS;
    page.image = Image(m_device, m_device.allocator(), info);
    const VkDescriptorSet set = m_renderer.createPictureSet();
    m_renderer.pointPictureSet(set, page.image.view(), m_sampler);
    page.texture.set = set;
}

void ThumbnailAtlas::upload()
{
    if (m_waiting.empty())
        return;
    size_t bytes = 0;
    std::set<int> pages;
    for (const Waiting & waiting : m_waiting)
    {
        bytes += bytesWithBorder(waiting.full.size, BORDER) + bytesWithBorder(waiting.half.size, BORDER / 2);
        pages.insert(waiting.place.page);
    }
    const auto staging = std::make_shared<Buffer>(m_device.allocator(), bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    const VkCommandBuffer commands = m_renderer.uploadCommands();
    m_renderer.retire([staging] {});
    for (const int index : pages)
    {
        Page & page = m_pages[size_t(index)];
        prepare(page);
        changeLayout(commands, page.image, page.ready ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL :
            VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        page.ready = true;
    }
    VkDeviceSize offset = 0;
    for (const Waiting & waiting : m_waiting)
        for (uint32_t level = 0; level < LEVELS; ++level)
        {
            const model::Image & image = level == 0 ? waiting.full : waiting.half;
            const int border = BORDER >> level;
            const VkOffset2D origin = originOf(waiting.place.slot);
            copyWithBorder(image, border, staging->data() + offset);
            const VkBufferImageCopy copy{.bufferOffset = offset,
                .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1},
                .imageOffset = {origin.x >> level, origin.y >> level, 0},
                .imageExtent = {uint32_t(image.size.width + 2 * border), uint32_t(image.size.height + 2 * border), 1}};
            vkCmdCopyBufferToImage(commands, *staging, m_pages[size_t(waiting.place.page)].image,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            offset += bytesWithBorder(image.size, border);
        }
    staging->flush();
    for (const int index : pages)
        changeLayout(commands, m_pages[size_t(index)].image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    m_waiting.clear();
}
}
