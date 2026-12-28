#include "logic/picture_requests.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace desktop
{
namespace
{
constexpr double LARGEST_MOVING_COPY = 1.0e6;
constexpr double LARGEST_MOVING_ON_SLOW_CHIP = 1.75e6;
}

std::optional<uint64_t> PictureRequests::next(uint64_t photo_number, const model::RenderRequest & request)
{
    if (m_asked && m_asked->photo_number == photo_number && asksForSame(m_asked->request, request))
        return std::nullopt;
    m_asked = Asked{photo_number, request};
    return ++m_last;
}

uint64_t PictureRequests::nextFinished()
{
    return ++m_last;
}

void PictureRequests::askAgain()
{
    m_asked.reset();
}

uint64_t PictureRequests::last() const
{
    return m_last;
}

bool haveSameLook(const model::RenderRequest & request, const model::RenderRequest & other)
{
    return request.profile == other.profile &&
        request.white_balance.temperature() == other.white_balance.temperature() &&
        request.white_balance.tint() == other.white_balance.tint() &&
        (request.state == other.state || *request.state == *other.state);
}

bool asksForSame(const model::RenderRequest & request, const model::RenderRequest & other)
{
    return request.region == other.region && request.output_size == other.output_size && haveSameLook(request, other);
}

model::Size pictureSize(model::Size visible, PictureCost cost, bool moving, double most_pixels)
{
    const double pixels = double(visible.width) * visible.height;
    const double most = std::min(most_pixels, cost == PictureCost::Low ? std::numeric_limits<double>::infinity() :
        cost == PictureCost::Copied ? LARGEST_MOVING_COPY : LARGEST_MOVING_ON_SLOW_CHIP);
    if (!moving || pixels <= most)
        return visible;
    const double scale = std::sqrt(most / pixels);
    return {std::max(1, int(visible.width * scale)), std::max(1, int(visible.height * scale))};
}
}
