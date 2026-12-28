#include "app/picture_source.h"

#include <algorithm>
#include <system/system.h>

namespace desktop
{
PictureSource::PictureSource(std::shared_ptr<model::Renderer> renderer, std::function<void()> on_ready,
    model::ViewId view, model::Priority priority) :
    m_renderer(std::move(renderer)), m_view(view), m_priority(priority), m_results(std::make_shared<Results>())
{
    m_results->on_ready = std::move(on_ready);
}

void PictureSource::request(PictureRequest request)
{
    request.render.format = model::OutputFormat::Rgba8;
    request.render.priority = m_priority;
    request.render.view = m_view;
    request.render.for_window = true;
    model::RenderRequest asked = request.render;
    m_renderer->render(std::move(request.render), [results = m_results, number = request.number,
        photo_number = request.photo_number, geometry = request.geometry,
        start = std::chrono::steady_clock::now(), asked = std::move(asked)](model::Result<model::RenderResult> result) {
        if (!result && (result.error().code == model::ErrorCode::Replaced ||
                        result.error().code == model::ErrorCode::Cancelled))
            return;
        const auto now = std::chrono::steady_clock::now(), before = results->last_finished.exchange(now);
        FinishedPicture finished{number, photo_number, geometry, asked, {}, {}};
        if (result && result->display_image)
            finished.picture = std::static_pointer_cast<gpu::DisplayPicture>(result->display_image);
        else if (result)
            finished.picture = std::move(result->image);
        else
            finished.picture = std::unexpected(result.error());
        if (result)
        {
            finished.statistics = result->statistics;
            finished.has_detail = result->finished;
            finished.detail_skipped = result->detail_skipped;
            finished.fringes_missing = asked.state->lens.fringes && !result->fringes_corrected;
            finished.time = {std::chrono::duration<double, std::milli>(now - std::max(start, before)).count(), start < before};
            results->in_memory = !result->display_image;
        }
        if (results->newest.put(number, std::move(finished)))
            results->on_ready();
    });
}

void PictureSource::reuse(FinishedPicture picture)
{
    const uint64_t number = picture.number;
    m_results->newest.put(number, std::move(picture));
}

std::function<void(FinishedPicture)> PictureSource::answers() const
{
    return [results = std::weak_ptr(m_results)](FinishedPicture picture) {
        const uint64_t number = picture.number;
        if (const auto open = results.lock(); open && open->newest.put(number, std::move(picture)))
            open->on_ready();
    };
}

std::optional<FinishedPicture> PictureSource::take()
{
    return m_results->newest.take();
}

bool PictureSource::hasPicture() const
{
    return m_results->newest.isWaiting();
}

PictureCost PictureSource::cost() const
{
    return m_results->in_memory ? PictureCost::Copied : system::hasSlowGraphics() ? PictureCost::SlowChip : PictureCost::Low;
}
}
