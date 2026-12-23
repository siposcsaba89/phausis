#include "logic/photo_order.h"

#include <algorithm>
#include <tuple>
#include <SDL3/SDL_stdinc.h>
#include <core/file_system.h>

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
    const auto system = std::chrono::clock_cast<std::chrono::system_clock>(time);
    return std::chrono::local_seconds(std::chrono::floor<std::chrono::seconds>(system).time_since_epoch());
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
            result += name[i] >= 'A' && name[i] <= 'Z' ? char(name[i] - 'A' + 'a') : name[i];
            ++i;
            continue;
        }
        result.append(DIGITS - std::min(DIGITS, end - i), '0');
        result += name.substr(i, end - i);
        i = end;
    }
    return result;
}

bool isFound(const std::string & name, const std::string & query)
{
    return query.empty() || SDL_strcasestr(name.c_str(), query.c_str());
}

std::vector<int> orderOf(std::span<const ListedFile * const> files, const PhotoSort & sort, const std::string & query)
{
    struct Entry
    {
        std::chrono::local_seconds time;
        const ListedFile * file;
        int index;
    };
    std::vector<Entry> found;
    for (size_t i = 0; i < files.size(); ++i)
        if (isFound(files[i]->name, query))
            found.push_back({sort.by == SortBy::Time ? files[i]->time() : std::chrono::local_seconds(), files[i], int(i)});
    std::ranges::sort(found, [&](const Entry & a, const Entry & b) {
        const Entry & first = sort.descending ? b : a;
        const Entry & second = sort.descending ? a : b;
        return std::tie(first.time, first.file->sort_name, first.file->stamp.path) <
            std::tie(second.time, second.file->sort_name, second.file->stamp.path);
    });
    std::vector<int> result;
    result.reserve(found.size());
    for (const Entry & entry : found)
        result.push_back(entry.index);
    return result;
}
}
