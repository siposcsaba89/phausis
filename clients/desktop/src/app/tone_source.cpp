#include "app/tone_source.h"

#include <algorithm>
#include <cmath>
#include "logic/curve_tones.h"

namespace desktop
{
namespace
{
constexpr model::ViewId TONE_VIEW{2};
constexpr double LONGEST_SIDE = 300.0;
}

ToneSource::ToneSource(std::shared_ptr<model::Renderer> renderer, std::function<void()> on_ready) :
    m_renderer(std::move(renderer)), m_results(std::make_shared<Results>())
{
    m_results->on_ready = std::move(on_ready);
}

void ToneSource::request(uint64_t photo_number, model::RenderRequest request)
{
    const model::Size size = request.output_size;
    const double scale = std::min(1.0, LONGEST_SIDE / std::max(size.width, size.height));
    request.output_size = {std::max(1, int(std::lround(size.width * scale))),
                           std::max(1, int(std::lround(size.height * scale)))};
    request.state = withoutCurve(*request.state);
    request.format = model::OutputFormat::Rgb8;
    request.priority = model::Priority::VisibleThumbnail;
    request.view = TONE_VIEW;
    const std::optional<uint64_t> number = m_requests.next(photo_number, request);
    if (!number)
        return;
    const auto profile = request.profile;
    const color::ColorTemperature white_balance = request.white_balance;
    m_renderer->render(std::move(request), [results = m_results, number = *number, photo_number, profile,
        white_balance](model::Result<model::RenderResult> result) {
        if (result)
            results->newest.put(number, {photo_number,
                shapeOf(countCurveInputs(result->image, *profile, white_balance))});
        uint64_t finished = results->finished;
        while (finished < number && !results->finished.compare_exchange_weak(finished, number))
        {
        }
        results->on_ready();
    });
}

std::optional<ToneSource::Tones> ToneSource::take()
{
    return m_results->newest.take();
}

bool ToneSource::hasTones() const
{
    return m_results->newest.isWaiting();
}

bool ToneSource::isBusy() const
{
    return m_results->finished < m_requests.last() || hasTones();
}
}
