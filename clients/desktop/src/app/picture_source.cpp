#include "app/picture_source.h"

namespace desktop
{
namespace
{
constexpr model::ViewId MAIN_VIEW{1};
}

PictureSource::PictureSource(std::shared_ptr<model::Renderer> renderer, std::function<void()> on_ready) :
    m_renderer(std::move(renderer)), m_results(std::make_shared<Results>())
{
    m_results->on_ready = std::move(on_ready);
}

void PictureSource::request(PictureRequest request)
{
    request.render.format = model::OutputFormat::Rgba8;
    request.render.priority = model::Priority::VisiblePreview;
    request.render.view = MAIN_VIEW;
    request.render.for_window = true;
    model::RenderRequest asked = request.render;
    m_renderer->render(std::move(request.render), [results = m_results, number = request.number,
        photo_number = request.photo_number, geometry = request.geometry,
        asked = std::move(asked)](model::Result<model::RenderResult> result) {
        if (!result && (result.error().code == model::ErrorCode::Replaced ||
                        result.error().code == model::ErrorCode::Cancelled))
            return;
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

bool PictureSource::copies() const
{
    return m_results->in_memory;
}
}
