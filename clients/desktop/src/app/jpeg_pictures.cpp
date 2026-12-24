#include "app/jpeg_pictures.h"

#include <algorithm>
#include <cmath>
#include <exception>
#include <utility>
#include <core/picture_tools.h>
#include "gpu/photo_texture.h"

namespace desktop
{
namespace
{
constexpr double MOST_PIXELS = 1.2e8; /// they take 640 MB on the graphics chip

/// The longest side of a picture that is large enough, but not too large for the chip.
int32_t sideFor(model::Size photo, model::Size wanted, int32_t largest_side)
{
    const int32_t longest = std::max(photo.width, photo.height);
    const double pixels = double(photo.width) * photo.height;
    const double most = std::min(double(largest_side), longest * std::min(1.0, std::sqrt(MOST_PIXELS / pixels)));
    return int32_t(std::clamp(double(std::max(wanted.width, wanted.height)), 1.0, most));
}

model::Result<model::Image> readPhoto(model::PhotoSource & source, const model::PhotoId & photo, const model::PhotoInfo & info,
    int32_t longest_side)
{
    try
    {
        const model::Size stored = info.sensor.size;
        const int32_t width = int32_t(std::ceil(double(longest_side) * stored.width / std::max(stored.width, stored.height)));
        return source.readPreview(photo, width).transform([&](model::Image && image) {
            return core::upright(core::reduced(std::move(image), longest_side), info.orientation);
        });
    }
    catch (const std::exception & error)
    {
        return std::unexpected(model::Error{model::ErrorCode::IoFailure, error.what()});
    }
}

model::Result<gpu::Picture> copyPhoto(gpu::Device & device, const model::Image & photo)
{
    try
    {
        return std::make_shared<gpu::PhotoTexture>(device, photo);
    }
    catch (const std::exception & error)
    {
        return std::unexpected(model::Error{model::ErrorCode::GpuFailure, error.what()});
    }
}
}

JpegPictures::JpegPictures(gpu::Device & device, std::shared_ptr<model::PhotoSource> source,
    std::function<void(FinishedPicture)> answer) :
    m_source(std::move(source)), m_link(std::make_shared<Link>()), m_largest_side(gpu::PhotoTexture::largestSide(device))
{
    m_link->device = &device;
    m_link->answer = std::move(answer);
}

JpegPictures::~JpegPictures()
{
    m_link->wanted = 0;
    const std::lock_guard lock(m_link->mutex);
    m_link->device = nullptr;
    m_link->answer = nullptr;
}

void JpegPictures::request(PictureRequest request, const model::PhotoId & photo, const model::PhotoInfo & info)
{
    m_link->wanted = request.number;
    const bool is_quick = request.render.may_be_unfinished;
    const int32_t whole = std::max(info.sensor.size.width, info.sensor.size.height);
    const int32_t side = sideFor(info.sensor.size, is_quick ? request.render.output_size : info.sensor.size, m_largest_side);
    m_drives.run(photo.path, [link = m_link, source = m_source, request = std::move(request), photo, info, side,
        has_all = !is_quick || side >= whole] {
        if (link->wanted != request.number)
            return;
        model::Result<model::Image> image = readPhoto(*source, photo, info, side);
        const std::lock_guard lock(link->mutex);
        if (!link->device || link->wanted != request.number)
            return;
        FinishedPicture finished{request.number, request.photo_number, request.geometry, request.render, {}, {}};
        finished.picture = image ? copyPhoto(*link->device, *image) : std::unexpected(image.error());
        finished.has_detail = has_all || !finished.picture;
        link->answer(std::move(finished));
    });
}
}
