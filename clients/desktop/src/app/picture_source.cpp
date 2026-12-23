#include "app/picture_source.h"

namespace desktop
{
namespace
{
constexpr model::ViewId MAIN_VIEW{1};
}

RendererPictures::RendererPictures(std::shared_ptr<model::Renderer> renderer, std::function<void()> on_ready) :
    m_renderer(std::move(renderer)), m_results(std::make_shared<Results>())
{
    m_results->on_ready = std::move(on_ready);
}

void RendererPictures::request(PictureRequest request)
{
    request.render.format = model::OutputFormat::Rgba8;
    request.render.priority = model::Priority::VisiblePreview;
    request.render.view = MAIN_VIEW;
    const model::Rect region = request.render.region;
    m_renderer->render(std::move(request.render), [results = m_results, number = request.number,
        photo_number = request.photo_number, region](model::Result<model::RenderResult> result) {
        if (!result && (result.error().code == model::ErrorCode::Replaced ||
                        result.error().code == model::ErrorCode::Cancelled))
            return;
        FinishedPicture finished{number, photo_number, region, {}};
        if (result)
            finished.picture = std::move(result->image);
        else
            finished.picture = std::unexpected(result.error());
        if (results->newest.put(number, std::move(finished)))
            results->on_ready();
    });
}

std::optional<FinishedPicture> RendererPictures::take()
{
    return m_results->newest.take();
}

bool RendererPictures::hasPicture() const
{
    return m_results->newest.isWaiting();
}

bool RendererPictures::copies() const
{
    return true;
}
}
