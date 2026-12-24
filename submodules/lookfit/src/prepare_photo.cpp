#include "samples.h"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace lookfit
{
namespace
{
/// Some cameras have a small and a full preview. The small one is only used when there is no other.
const int PREVIEW_WIDTH = 2000;
const int MIN_PREVIEW_SIDE = 1000;
const double MAX_SHAPE_DIFFERENCE = 0.01;
const double MIN_CORRELATION = 0.9;
const double MAX_RESIDUAL = 0.75;
const int MIN_SAMPLES = 1000;

std::optional<Eigen::Matrix3d> startMatrix(const model::PhotoInfo & info)
{
    const std::string_view make = info.metadata.make;
    const bool is_good_start = make.starts_with("OLYMPUS") || make.starts_with("OM Digital");
    if (!is_good_start || info.own_profiles.empty() || info.own_profiles.front().T_ForwardMatrices.empty())
        return std::nullopt;
    const Eigen::Matrix3f from_identity = color::forwardMatrixFromSrgb(Eigen::Matrix3f::Identity());
    const Eigen::Matrix3f matrix = from_identity.inverse() * info.own_profiles.front().T_ForwardMatrices.front();
    return (matrix.rowwise().sum().cwiseInverse().asDiagonal() * matrix).cast<double>();
}

double longToShort(double a, double b)
{
    return std::max(a, b) / std::min(a, b);
}

std::optional<model::SkipReason> checkInfo(const model::PhotoInfo & info, const model::LookRequest & request)
{
    if (std::ranges::find(request.cameras, info.metadata.model) == request.cameras.end())
        return model::SkipReason::OtherCamera;
    if (info.metadata.picture_style != request.picture_style)
        return model::SkipReason::OtherStyle;
    if (info.is_finished || !info.as_shot_neutral || info.sensor.linearization.active_area.w <= 0 ||
        info.sensor.linearization.active_area.h <= 0)
        return model::SkipReason::Unreadable;
    return std::nullopt;
}
}

std::expected<PreparedPhoto, model::SkipReason> preparePhoto(model::PhotoSource & source, const model::PhotoId & photo,
    const model::LookRequest & request, const std::atomic<bool> & stop)
{
    using model::SkipReason;

    const auto info = source.readInfo(photo);
    if (!info)
        return std::unexpected(SkipReason::Unreadable);
    if (const auto reason = checkInfo(*info, request))
        return std::unexpected(*reason);

    PicturePlanes picture;
    const color::Rect2i & area = info->sensor.linearization.active_area;
    {
        const auto preview = source.readPreview(photo, PREVIEW_WIDTH);
        if (!preview || std::max(preview->size.width, preview->size.height) < MIN_PREVIEW_SIDE)
            return std::unexpected(SkipReason::SmallPreview);
        const double shape = longToShort(preview->size.width, preview->size.height) / longToShort(area.w, area.h);
        if (std::abs(shape - 1.0) > MAX_SHAPE_DIFFERENCE)
            return std::unexpected(SkipReason::OtherShape);
        picture = readPicture(*preview, info->preview_colours);
    }
    if (stop)
        return std::unexpected(SkipReason::Unreadable);

    const model::Size size = picture.texture.size;
    const bool is_upright = (size.width >= size.height) == (area.w >= area.h);
    RawPlanes raw;
    {
        const auto samples = source.readSensorData(photo);
        if (!samples)
            return std::unexpected(SkipReason::Unreadable);
        auto planes = readRaw(info->sensor, *samples, *info->as_shot_neutral,
            is_upright ? size : model::Size{size.height, size.width});
        if (!planes)
            return std::unexpected(SkipReason::Unreadable);
        raw = std::move(*planes);
    }
    if (stop)
        return std::unexpected(SkipReason::Unreadable);

    const auto positive = [](Plane plane) {
        for (float & value : plane.values)
            value = std::max(value, 0.0f);
        return plane;
    };
    const Plane picture_luminance = positive(luminance(picture.linear));
    const RoughMatch rough = matchRoughly(picture_luminance, positive(luminance(raw.colours)));
    if (rough.correlation < MIN_CORRELATION)
        return std::unexpected(SkipReason::NoMatch);
    for (Plane & plane : raw.colours)
        plane = turned(plane, rough.quarter_turns);
    raw.clipped = turned(raw.clipped, rough.quarter_turns);

    const FineMatch fine = matchFinely(picture_luminance, positive(luminance(raw.colours)), rough.alignment, stop);
    if (!fine.residual || *fine.residual > MAX_RESIDUAL)
        return std::unexpected(SkipReason::NoMatch);

    PreparedPhoto prepared{photo, drawSamples(picture, raw, fine.alignment), startMatrix(*info)};
    if (std::min(prepared.samples.fit.camera.cols(), prepared.samples.test.camera.cols()) < MIN_SAMPLES)
        return std::unexpected(SkipReason::FewSamples);
    return prepared;
}
}
