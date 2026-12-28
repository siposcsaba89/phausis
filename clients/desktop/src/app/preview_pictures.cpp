#include "app/preview_pictures.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <utility>
#include <core/picture_tools.h>

namespace desktop
{
namespace
{
constexpr double FULL_SIZE = 0.95;

struct Preview
{
    model::Image image;
    model::Size photo; /// upright
    bool is_largest = false;
};

model::Result<Preview> readPreview(model::PhotoSource & source, const std::filesystem::path & photo, model::Size window, int32_t largest_side)
{
    const auto info = source.readInfo({photo});
    if (!info)
        return std::unexpected(info.error());
    const model::Size stored = info->sensor.size;
    const auto turned = [is_upright = color::Geometry{{stored.width, stored.height}, info->orientation}.imageSize().x() == stored.width](
        model::Size size) { return is_upright ? size : model::Size{size.height, size.width}; };
    const model::Size lying = turned(window);
    const int32_t width = int32_t(std::ceil(std::min({double(lying.width), double(lying.height) * stored.width / stored.height,
        double(stored.width)})));
    return source.readPreview({photo}, width).transform([&](model::Image && image) {
        const bool is_largest = image.size.width <= width;
        image = core::upright(core::reduced(std::move(image), largest_side), info->orientation);
        if (info->preview_colours == model::PreviewColours::AdobeRgb)
            image = core::srgbFromAdobe(std::move(image));
        return Preview{std::move(image), turned(stored), is_largest};
    });
}

template <typename Function>
auto withoutExceptions(model::ErrorCode code, Function function) -> decltype(function())
{
    try
    {
        return function();
    }
    catch (const std::exception & error)
    {
        return std::unexpected(model::Error{code, error.what()});
    }
}
}

bool PreviewPictures::Stored::isFullSize() const
{
    return texture->size().width >= FULL_SIZE * photo.width;
}

bool PreviewPictures::Entry::serves(const Wanted & wanted) const
{
    return photo.photo == wanted.photo && photo.version == wanted.version && (is_largest ||
        (photo.window.width >= wanted.window.width && photo.window.height >= wanted.window.height));
}

bool PreviewPictures::Link::isWanted(uint64_t number) const
{
    const std::lock_guard lock(mutex);
    return std::ranges::contains(entries, number, &Entry::number);
}

PreviewPictures::PreviewPictures(gpu::Device & device, std::shared_ptr<model::PhotoSource> source, std::function<void()> on_ready) :
    m_source(std::move(source)), m_link(std::make_shared<Link>()), m_largest_side(gpu::PhotoTexture::largestSide(device))
{
    m_link->device = &device;
    m_link->on_ready = std::move(on_ready);
}

PreviewPictures::~PreviewPictures()
{
    want({});
    const std::lock_guard lock(m_link->device_mutex);
    m_link->device = nullptr;
    m_link->on_ready = nullptr;
}

void PreviewPictures::want(const std::vector<Wanted> & photos)
{
    std::vector<Entry> dropped; // ends after the lock
    const std::lock_guard lock(m_link->mutex);
    std::vector<Entry> & entries = m_link->entries;
    const auto unwanted = std::ranges::stable_partition(entries, [&](const Entry & entry) {
        return std::ranges::any_of(photos, [&](const Wanted & photo) { return entry.serves(photo); });
    });
    std::ranges::move(unwanted, std::back_inserter(dropped));
    entries.erase(unwanted.begin(), unwanted.end());
    for (const Wanted & photo : photos)
    {
        if (std::ranges::any_of(entries, [&](const Entry & entry) { return entry.serves(photo); }))
            continue;
        entries.push_back({++m_number, photo});
        m_drives.run(photo.photo, [link = m_link, source = m_source, photo, number = m_number, largest_side = m_largest_side] {
            if (!link->isWanted(number))
                return;
            auto preview = withoutExceptions(model::ErrorCode::IoFailure, [&] {
                return readPreview(*source, photo.photo, photo.window, largest_side);
            });
            const std::lock_guard device_lock(link->device_mutex);
            if (!link->device || !link->isWanted(number))
                return;
            auto picture = withoutExceptions(model::ErrorCode::GpuFailure, [&]() -> model::Result<Picture> {
                if (!preview)
                    return std::unexpected(preview.error());
                return std::make_shared<const Stored>(std::make_shared<gpu::PhotoTexture>(*link->device, preview->image), preview->photo);
            });
            {
                const std::lock_guard entry_lock(link->mutex);
                const auto entry = std::ranges::find(link->entries, number, &Entry::number);
                if (entry == link->entries.end())
                    return;
                entry->picture = std::move(picture);
                entry->is_largest = !preview || preview->is_largest;
            }
            link->on_ready();
        });
    }
}

const model::Result<PreviewPictures::Picture> * PreviewPictures::find(const Wanted & photo) const
{
    const std::lock_guard lock(m_link->mutex);
    const auto entry = std::ranges::find_if(m_link->entries, [&](const Entry & other) { return other.serves(photo); });
    return entry != m_link->entries.end() && entry->picture ? &*entry->picture : nullptr;
}

bool PreviewPictures::isIdle() const
{
    const std::lock_guard lock(m_link->mutex);
    return std::ranges::all_of(m_link->entries, [](const Entry & entry) { return entry.picture.has_value(); });
}
}
