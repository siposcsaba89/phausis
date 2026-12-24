#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include "core/mark.h"
#include "core/photo_catalogue.h"

namespace core
{
/// Which photos somebody wants to see. A photo must fit everything that is given.
struct PhotoFilter
{
    int min_rating = 0;
    int max_rating = Mark::MAX_RATING;
    std::set<Flag> flags = {}; /// empty: all
    std::optional<bool> is_edited = {};
    std::optional<bool> is_jpeg = {}; /// true: only JPEGs without a raw file, false: only raw photos
    std::string camera = {}; /// the whole name. Empty: all
    std::string lens = {};
    std::optional<int32_t> min_iso = {};
    std::optional<int32_t> max_iso = {};
    std::optional<std::chrono::year_month_day> from = {}; /// first day
    std::optional<std::chrono::year_month_day> to = {}; /// last day

    bool operator==(const PhotoFilter &) const = default;

    bool isEmpty() const { return *this == PhotoFilter(); }
    /// Some of it is written only in the raw file.
    bool needsDetails() const;
    /// Without details, a photo fits no filter that needs them.
    bool matches(const ListedPhoto & photo, const PhotoDetails * details) const;
};

/// 2020-08-01
std::optional<std::chrono::year_month_day> parseDay(std::string_view text);
}
