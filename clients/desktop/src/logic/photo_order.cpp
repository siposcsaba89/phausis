#include "logic/photo_order.h"

#include <algorithm>
#include <tuple>
#include <utility>
#include <SDL3/SDL_stdinc.h>
#include <core/file_system.h>
#include <core/local_time.h>
#include "system/collation.h"

namespace desktop
{
namespace
{
constexpr size_t DIGITS = 20;

bool isDigit(char c)
{
    return c >= '0' && c <= '9';
}
}

ListedFile::ListedFile(catalog::FileStamp file) :
    stamp(std::move(file)), name(core::toUtf8(stamp.path.filename())), sort_name(sortName(name))
{
}

std::chrono::local_seconds ListedFile::time() const
{
    if (capture_time)
        return *capture_time;
    const std::filesystem::file_time_type time{std::filesystem::file_time_type::duration(stamp.time)};
    return std::chrono::local_seconds(core::toSystemTime(time).time_since_epoch());
}

PathText ListedFile::folder() const
{
    const PathText path = stamp.path.native();
    return path.substr(0, path.find_last_of(std::filesystem::path::preferred_separator));
}

std::string sortName(std::string_view name)
{
    std::string result;
    for (size_t i = 0; i < name.size();)
    {
        size_t end = i;
        while (end < name.size() && isDigit(name[end]))
            ++end;
        if (end == i)
        {
            result += name[i++];
            continue;
        }
        result.append(DIGITS - std::min(DIGITS, end - i), '0');
        result += name.substr(i, end - i);
        i = end;
    }
    return system::collationKey(result);
}

bool isFound(const std::string & name, const std::string & query)
{
    return query.empty() || SDL_strcasestr(name.c_str(), query.c_str());
}

std::vector<int> orderOf(std::span<const ListedFile * const> files, const PhotoSort & sort, const std::string & query,
    const IsWanted & is_wanted)
{
    struct Entry
    {
        std::optional<double> value;
        std::chrono::local_seconds time;
        const ListedFile * file;
        int index;
    };
    const auto value_of = [&](const ListedFile & file) -> std::optional<double> {
        switch (sort.by)
        {
        case SortBy::Time:
        case SortBy::Name: return 0.0;
        case SortBy::Rating: return file.mark.rating;
        case SortBy::Sharpness: return file.sharpness;
        }
        std::unreachable();
    };
    std::vector<Entry> found;
    for (size_t i = 0; i < files.size(); ++i)
        if ((!is_wanted || is_wanted(int(i))) && isFound(files[i]->name, query))
            found.push_back({value_of(*files[i]), sort.by == SortBy::Name ? std::chrono::local_seconds() : files[i]->time(), files[i], int(i)});
    std::ranges::sort(found, [&](const Entry & a, const Entry & b) {
        if (a.value.has_value() != b.value.has_value())
            return a.value.has_value();
        const Entry & first = sort.descending ? b : a;
        const Entry & second = sort.descending ? a : b;
        return std::tie(first.value, first.time, first.file->sort_name, first.file->stamp.path) <
            std::tie(second.value, second.time, second.file->sort_name, second.file->stamp.path);
    });
    std::vector<int> result;
    result.reserve(found.size());
    for (const Entry & entry : found)
        result.push_back(entry.index);
    return result;
}
}
