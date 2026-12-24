#include "app/whole_picture.h"

#include <algorithm>
#include <cmath>

namespace desktop
{
namespace
{
constexpr model::ViewId WHOLE_VIEW{4};
/// About as large as the fitted photo in a usual window, so clipped spots get lost in neither or in both.
constexpr double LONGEST_SIDE = 1200.0;
constexpr double ROUGH_SIDE = 600.0;
}

WholePicture::WholePicture(std::shared_ptr<model::Renderer> renderer, std::function<void()> on_ready) :
    m_source(std::move(renderer), std::move(on_ready), WHOLE_VIEW, model::Priority::VisibleThumbnail)
{
}

void WholePicture::request(uint64_t photo_number, const color::Geometry & geometry, model::Size photo,
    model::RenderRequest look, bool is_rough)
{
    const double scale = std::min(1.0, (is_rough ? ROUGH_SIDE : LONGEST_SIDE) / std::max(photo.width, photo.height));
    look.region = {};
    look.output_size = {std::max(1, int(std::lround(photo.width * scale))), std::max(1, int(std::lround(photo.height * scale)))};
    if (const std::optional<uint64_t> number = m_requests.next(photo_number, look))
        m_source.request({*number, photo_number, geometry, std::move(look)});
}

bool WholePicture::isRough(const model::RenderRequest & picture)
{
    return std::max(picture.output_size.width, picture.output_size.height) <= ROUGH_SIDE;
}

std::optional<FinishedPicture> WholePicture::take()
{
    std::optional<FinishedPicture> picture = m_source.take();
    if (picture)
        m_taken = picture->number;
    if (picture && picture->picture)
        m_newest = Newest{picture->photo_number, picture->geometry, picture->render};
    if (picture && picture->statistics && !isBusy())
        m_requests.askAgain();
    return picture;
}

const WholePicture::Newest * WholePicture::newest(uint64_t photo_number) const
{
    return m_newest && m_newest->photo_number == photo_number ? &*m_newest : nullptr;
}

bool WholePicture::hasNewest(uint64_t photo_number, const model::RenderRequest & look, bool rough_is_enough) const
{
    const Newest * picture = newest(photo_number);
    return picture && haveSameLook(picture->render, look) && (rough_is_enough || !isRough(picture->render));
}

bool WholePicture::hasPicture() const
{
    return m_source.hasPicture();
}

bool WholePicture::isBusy() const
{
    return m_taken < m_requests.last();
}
}
