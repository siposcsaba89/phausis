#include "core/import_folders.h"

#include <algorithm>
#include <format>
#include <utility>
#include <vector>
#include "file_names.h"

namespace fs = std::filesystem;

namespace core
{
namespace
{
using namespace std::chrono_literals;

const std::chrono::year_month_day EXAMPLE_DAY = 2020y / 8 / 1;

std::unexpected<model::Error> refuse(const std::string & reason)
{
    return std::unexpected(model::Error{model::ErrorCode::InvalidValue, "this folder format cannot be used: " + reason});
}

model::Result<std::string> withDate(std::string_view part, std::chrono::year_month_day day)
{
    std::string result;
    while (!part.empty())
    {
        const size_t start = part.find_first_of("{}");
        result += part.substr(0, start);
        if (start == part.npos)
            break;
        part.remove_prefix(start);
        if (part.starts_with("{year}"))
            result += std::format("{:04}", int(day.year()));
        else if (part.starts_with("{month}"))
            result += std::format("{:02}", unsigned(day.month()));
        else if (part.starts_with("{day}"))
            result += std::format("{:02}", unsigned(day.day()));
        else
            return refuse("only {year}, {month} and {day} can be between braces");
        part.remove_prefix(part.find('}') + 1);
    }
    return result;
}
}

model::Result<fs::path> folderOf(std::string_view format, std::chrono::year_month_day day)
{
    if (!format.contains("{year}"))
        return refuse("{year} is missing");
    if (format.contains("{day}") && !format.contains("{month}"))
        return refuse("{day} needs {month}");
    fs::path result;
    for (;;)
    {
        const size_t end = format.find_first_of("/\\");
        const auto name = withDate(format.substr(0, end), day);
        if (!name)
            return std::unexpected(name.error());
        const auto checked = checkedName(*name);
        if (!checked)
            return checked;
        result /= *checked;
        if (end == format.npos)
            return result;
        format.remove_prefix(end + 1);
    }
}

model::Result<std::string> exampleOf(std::string_view format)
{
    return folderOf(format, EXAMPLE_DAY).transform([](const fs::path & folder) {
        const std::u8string text = folder.generic_u8string();
        return std::string(text.begin(), text.end());
    });
}

model::Result<fs::path> findFolderOf(FileSystem & disk, const fs::path & root, std::string_view format,
    std::chrono::year_month_day day)
{
    auto folder = folderOf(format, day);
    if (!folder)
        return folder;
    const fs::path wanted = root / *folder;
    if (!format.substr(format.find_last_of("/\\") + 1).contains("{day}"))
        return wanted;
    const auto names = disk.folderNames(wanted.parent_path());
    if (!names && names.error().code == model::ErrorCode::NotFound)
        return wanted;
    if (!names)
        return std::unexpected(names.error());
    const auto key = nameKey(wanted.filename());
    std::vector<fs::path> longer;
    for (const fs::path & name : *names)
    {
        const auto other = nameKey(name);
        if (other == key)
            return wanted.parent_path() / name;
        if (other.starts_with(key) && (other[key.size()] == ' ' || other[key.size()] == '_' || other[key.size()] == '-'))
            longer.push_back(name);
    }
    return longer.size() == 1 ? wanted.parent_path() / longer.front() : wanted;
}
}
