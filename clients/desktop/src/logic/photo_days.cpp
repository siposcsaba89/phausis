#include <logic/photo_days.h>

#include <string_view>
#include <logic/folder_tree.h>

namespace desktop
{
namespace
{
using PathText = std::basic_string_view<std::filesystem::path::value_type>;

PathText folderOf(const ListedFile & photo)
{
    const PathText path = photo.stamp.path.native();
    return path.substr(0, path.find_last_of(std::filesystem::path::preferred_separator));
}
}

std::vector<PhotoDay> daysOf(int count, const std::function<const ListedFile &(int)> & photo_at, const std::filesystem::path & shown_folder)
{
    std::vector<PhotoDay> days;
    bool has_one_folder = true;
    const auto finish = [&] {
        if (days.empty() || !has_one_folder)
            return;
        const std::filesystem::path folder = photo_at(days.back().first).stamp.path.parent_path();
        if (folder != shown_folder)
            days.back().folder = folderLabel(folder);
    };
    for (int i = 0; i < count; ++i)
    {
        const ListedFile & photo = photo_at(i);
        const auto day = std::chrono::floor<std::chrono::days>(photo.time());
        if (days.empty() || days.back().day != day)
        {
            finish();
            days.push_back({.day = day, .first = i});
            has_one_folder = true;
        }
        PhotoDay & now = days.back();
        ++now.count;
        has_one_folder = has_one_folder && folderOf(photo) == folderOf(photo_at(now.first));
    }
    finish();
    return days;
}

std::string dayTitle(const Texts & texts, std::chrono::local_days day)
{
    return texts("format.weekday_and_day", {{"weekday", texts("weekday." + std::to_string(std::chrono::weekday(day).iso_encoding()))},
        {"day", texts.day(std::chrono::year_month_day(day))}});
}
}
