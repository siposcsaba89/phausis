#include "logic/look_credits.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>
#include <nlohmann/json.hpp>

namespace fs = std::filesystem;

namespace desktop
{
namespace
{
constexpr std::pair<const char *, const char *> LICENCES[] = {
    {"CC BY-SA 4.0", "https://creativecommons.org/licenses/by-sa/4.0/"},
    {"CC0 1.0", "https://creativecommons.org/publicdomain/zero/1.0/"}};

std::string textOf(const nlohmann::json & json, const char * name)
{
    return json.contains(name) && json[name].is_string() ? json[name].get<std::string>() : std::string();
}

std::string nameOfLicence(const std::string & text)
{
    for (const auto & [name, page] : LICENCES)
        if (text == page)
            return name;
    return text;
}

std::string withoutSpaces(const std::string & page)
{
    std::string result;
    for (const char letter : page)
        letter == ' ' ? result += "%20" : result += letter;
    return result;
}
}

std::vector<LookCredit> readLookCredits(const fs::path & profiles)
{
    std::vector<LookCredit> credits;
    std::error_code error;
    for (fs::directory_iterator it(profiles, error), end; !error && it != end; it.increment(error))
    {
        if (it->path().extension() != ".json")
            continue;
        std::ifstream stream(it->path(), std::ios::binary);
        const nlohmann::json json = nlohmann::json::parse(stream, nullptr, false);
        if (!json.is_object() || !json.contains("fitted_from") || !json["fitted_from"].is_array())
            continue;
        for (const nlohmann::json & photo : json["fitted_from"])
        {
            if (!photo.is_object() || textOf(photo, "author").empty())
                continue;
            LookCredit credit{textOf(photo, "author"), textOf(json, "name"), nameOfLicence(textOf(photo, "licence")),
                withoutSpaces(textOf(photo, "source"))};
            if (std::ranges::none_of(credits, [&](const LookCredit & other) {
                    return other.author == credit.author && other.page == credit.page;
                }))
                credits.push_back(std::move(credit));
        }
    }
    std::ranges::stable_sort(credits, {}, [](const LookCredit & credit) { return std::pair(credit.author, credit.look); });
    return credits;
}

std::string pageOfLicence(const std::string & licence)
{
    for (const auto & [name, page] : LICENCES)
        if (licence == name)
            return page;
    return {};
}
}
