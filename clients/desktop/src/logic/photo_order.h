#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <core/mark.h>
#include <core/photo_search.h>
#include <catalog/photo_cache.h>

namespace desktop
{
using core::SortBy;

struct PhotoSort
{
    SortBy by = SortBy::Time;
    bool descending = true;

    bool operator==(const PhotoSort &) const = default;
};

using PathText = std::basic_string_view<std::filesystem::path::value_type>;

struct ListedFile
{
    catalog::FileStamp stamp;
    std::string name;
    std::string sort_name;
    std::optional<std::chrono::local_seconds> capture_time;
    core::Mark mark;
    std::optional<float> sharpness;

    explicit ListedFile(catalog::FileStamp stamp);
    /// The time of the file as long as the one in the photo is not known.
    std::chrono::local_seconds time() const;
    PathText folder() const;
};

/// Only to compare: IMG_10 comes after IMG_9, and accented letters are where the system has them.
std::string sortName(std::string_view name);
/// Capital letters do not matter, accents do.
bool isFound(const std::string & name, const std::string & query);

/// The function gets an index.
using IsWanted = std::function<bool(int)>;

/// Which files are shown, as indices. Those without a sharpness are last in both directions.
std::vector<int> orderOf(std::span<const ListedFile * const> files, const PhotoSort & sort, const std::string & query,
    const IsWanted & is_wanted = {});

template <typename File>
std::vector<int> orderOf(const std::vector<File> & files, const PhotoSort & sort, const std::string & query, const IsWanted & is_wanted = {})
{
    std::vector<const ListedFile *> listed;
    listed.reserve(files.size());
    for (const File & file : files)
        listed.push_back(&file);
    return orderOf(std::span<const ListedFile * const>(listed), sort, query, is_wanted);
}
}
