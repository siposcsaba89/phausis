#include "photo_checks.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <color/mosaic.h>

namespace lookfit
{
namespace
{
bool isMonochrome(std::string style)
{
    std::ranges::transform(style, style.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; });
    return style == "bw" || std::ranges::any_of(std::initializer_list<std::string_view>{"mono", "b&w", "b/w", "sepia"},
        [&](std::string_view name) { return style.contains(name); });
}
}

std::optional<model::SkipReason> checkPhoto(const model::PhotoInfo & info)
{
    const color::Rect2i & area = info.sensor.linearization.active_area;
    if (info.is_finished || !info.as_shot_neutral || info.own_profiles.empty() || area.w <= 0 || area.h <= 0)
        return model::SkipReason::Unreadable;
    if (!color::isBayer(info.sensor.mosaic))
        return model::SkipReason::OtherSensor;
    if (!info.has_camera_previews)
        return model::SkipReason::ConvertedFile;
    if (isMonochrome(info.metadata.picture_style.value_or("")))
        return model::SkipReason::Monochrome;
    if (info.metadata.has_creative_filter.value_or(false))
        return model::SkipReason::CreativeFilter;
    if (!info.preview_colours)
        return model::SkipReason::UnknownColours;
    return std::nullopt;
}
}
