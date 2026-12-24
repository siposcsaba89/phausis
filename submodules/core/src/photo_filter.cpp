#include "core/photo_filter.h"

#include <charconv>

namespace core
{
bool PhotoFilter::needsDetails() const
{
    return !camera.empty() || !lens.empty() || min_iso || max_iso || from || to;
}

bool PhotoFilter::matches(const ListedPhoto & photo, const PhotoDetails * details) const
{
    const Mark & mark = photo.mark;
    if (mark.rating < min_rating || mark.rating > max_rating || (!flags.empty() && !flags.contains(mark.flag)) ||
        (is_edited && *is_edited != photo.is_edited) || (is_jpeg && *is_jpeg != model::isJpegName(photo.photo.path)))
        return false;
    if (!needsDetails())
        return true;
    if (!details || (!camera.empty() && details->camera != camera) || (!lens.empty() && details->lens != lens))
        return false;
    if ((min_iso || max_iso) && (!details->iso || *details->iso < min_iso.value_or(*details->iso) ||
        *details->iso > max_iso.value_or(*details->iso)))
        return false;
    if (!from && !to)
        return true;
    if (!details->capture_time)
        return false;
    const auto day = std::chrono::floor<std::chrono::days>(*details->capture_time);
    return (!from || day >= std::chrono::local_days(*from)) && (!to || day <= std::chrono::local_days(*to));
}

std::optional<std::chrono::year_month_day> parseDay(std::string_view text)
{
    const auto number = [&](size_t start, size_t count) {
        int value = -1;
        const char * end = text.data() + start + count;
        const auto [stopped, error] = std::from_chars(text.data() + start, end, value);
        return error == std::errc() && stopped == end ? value : -1;
    };
    if (text.size() != 10 || text[4] != '-' || text[7] != '-')
        return std::nullopt;
    const int year = number(0, 4), month = number(5, 2), day = number(8, 2);
    if (year < 0 || month < 0 || day < 0)
        return std::nullopt;
    const std::chrono::year_month_day result{std::chrono::year(year), std::chrono::month(unsigned(month)), std::chrono::day(unsigned(day))};
    return result.ok() ? std::optional(result) : std::nullopt;
}
}
