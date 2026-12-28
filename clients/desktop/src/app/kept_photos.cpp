#include <app/kept_photos.h>

#include <algorithm>
#include <exception>
#include <iterator>
#include <utility>
#include <core/document.h>
#include <gpu/photo_texture.h>
#include <logic/log_error.h>

namespace desktop
{
namespace
{
constexpr model::ViewId VIEWS[KeptPhotos::MOST] = {model::ViewId{9}, model::ViewId{10}, model::ViewId{11}};
}

bool KeptPhotos::Link::isWanted(uint64_t number) const
{
    const std::lock_guard lock(mutex);
    return std::ranges::contains(entries, number, &Entry::number);
}

void KeptPhotos::Link::finish(uint64_t number, model::Result<model::RenderResult> result)
{
    const std::lock_guard device_lock(device_mutex);
    if (!device || !isWanted(number))
        return;
    if (!result)
        return logError("The whole photo was not rendered", result.error());
    PreviewPictures::Picture picture;
    try
    {
        const auto texture = std::make_shared<gpu::PhotoTexture>(*device, result->image);
        picture = std::make_shared<const PreviewPictures::Stored>(texture, texture->size());
    }
    catch (const std::exception & error)
    {
        return logError("The whole photo was not kept", {model::ErrorCode::GpuFailure, error.what()});
    }
    {
        const std::lock_guard lock(mutex);
        const auto entry = std::ranges::find(entries, number, &Entry::number);
        if (entry == entries.end())
            return;
        entry->picture = std::move(picture);
    }
    on_ready();
}

KeptPhotos::KeptPhotos(const Shared & shared, gpu::Device & device, std::function<void()> on_ready) :
    m_shared(shared), m_link(std::make_shared<Link>()), m_largest_side(gpu::PhotoTexture::largestSide(device))
{
    m_link->device = &device;
    m_link->on_ready = std::move(on_ready);
}

KeptPhotos::~KeptPhotos()
{
    want({});
    const std::lock_guard lock(m_link->device_mutex);
    m_link->device = nullptr;
    m_link->on_ready = nullptr;
}

void KeptPhotos::want(const std::vector<Wanted> & photos)
{
    std::vector<Entry> dropped; // ends after the lock
    std::vector<Entry> added;
    {
        const std::lock_guard lock(m_link->mutex);
        std::vector<Entry> & entries = m_link->entries;
        const auto unwanted = std::ranges::stable_partition(entries, [&](const Entry & entry) {
            return std::ranges::contains(photos, entry.photo);
        });
        std::ranges::move(unwanted, std::back_inserter(dropped));
        entries.erase(unwanted.begin(), unwanted.end());
        for (const Wanted & photo : photos)
        {
            const auto view = std::ranges::find_if(VIEWS, [&](model::ViewId id) { return !std::ranges::contains(entries, id, &Entry::view); });
            if (std::ranges::contains(entries, photo, &Entry::photo) || view == std::end(VIEWS))
                continue;
            entries.push_back({++m_number, photo, *view});
            added.push_back(entries.back());
        }
    }
    for (const Entry & entry : added)
        start(entry);
}

void KeptPhotos::start(const Entry & entry)
{
    m_shared.workspace.submit({{entry.photo.photo}}, m_alive.guard([this, number = entry.number, view = entry.view](core::Command & command) {
        const core::Document & document = command.document();
        const model::Size size = document.imageSize();
        if (m_link->isWanted(number) && !document.isOnlyShown() && std::max(size.width, size.height) <= m_largest_side)
        {
            model::RenderRequest request = document.renderRequest(document.state());
            request.region = {};
            request.output_size = size;
            request.format = model::OutputFormat::Rgb8;
            request.priority = model::Priority::Export;
            request.view = view;
            m_shared.workspace.services().renderer->render(std::move(request), [link = m_link, number](model::Result<model::RenderResult> result) {
                link->finish(number, std::move(result));
            });
        }
        command.finish(core::CommandResult{});
    }), [](const model::Result<core::CommandResult> & done) {
        if (!done)
            logError("The whole photo was not opened", done.error());
    });
}

bool KeptPhotos::has(const Wanted & photo) const
{
    const std::lock_guard lock(m_link->mutex);
    return std::ranges::contains(m_link->entries, photo, &Entry::photo);
}

PreviewPictures::Picture KeptPhotos::find(const Wanted & photo) const
{
    const std::lock_guard lock(m_link->mutex);
    const auto entry = std::ranges::find(m_link->entries, photo, &Entry::photo);
    return entry != m_link->entries.end() ? entry->picture : nullptr;
}
}
