#include "logic/picture_requests.h"

#include <algorithm>
#include <cmath>

namespace desktop
{
namespace
{
constexpr double LARGEST_MOVING_COPY = 1.0e6;
}

std::optional<uint64_t> PictureRequests::next(uint64_t photo_number, const model::RenderRequest & request)
{
    if (m_asked && m_asked->photo_number == photo_number)
    {
        const model::RenderRequest & asked = m_asked->request;
        const bool same_look = asked.profile == request.profile &&
            asked.white_balance.temperature() == request.white_balance.temperature() &&
            asked.white_balance.tint() == request.white_balance.tint() &&
            (asked.state == request.state || *asked.state == *request.state);
        if (same_look && asked.region == request.region && asked.output_size == request.output_size)
            return std::nullopt;
    }
    m_asked = Asked{photo_number, request};
    return ++m_last;
}

uint64_t PictureRequests::nextFinished()
{
    return ++m_last;
}

uint64_t PictureRequests::last() const
{
    return m_last;
}

model::Size pictureSize(model::Size visible, bool copied, bool moving)
{
    const double pixels = double(visible.width) * visible.height;
    if (!copied || !moving || pixels <= LARGEST_MOVING_COPY)
        return visible;
    const double scale = std::sqrt(LARGEST_MOVING_COPY / pixels);
    return {std::max(1, int(visible.width * scale)), std::max(1, int(visible.height * scale))};
}
}
