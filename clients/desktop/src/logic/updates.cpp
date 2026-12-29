#include <logic/updates.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <compare>
#include <utility>
#include <variant>
#include <vector>
#include <nlohmann/json.hpp>

namespace desktop
{
namespace
{
constexpr std::string_view DIGITS = "0123456789";
constexpr std::string_view LETTERS = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
constexpr std::string_view SCHEME = "https://";
constexpr std::string_view RELEASES = "https://github.com";
constexpr size_t LONGEST_VERSION = 64;
constexpr size_t LONGEST_ADDRESS = 500;
constexpr int FORMAT = 1;
constexpr int64_t DAY_SECONDS = 24 * 60 * 60;

/// The order of the alternatives is the one of SemVer: a number comes before a word.
using Identifier = std::variant<uint64_t, std::string>;

struct Version
{
    std::array<uint64_t, 3> numbers{};
    std::vector<Identifier> prerelease;
};

bool consistsOf(std::string_view text, std::string_view characters)
{
    return !text.empty() && text.find_first_not_of(characters) == text.npos;
}

std::vector<std::string_view> split(std::string_view text)
{
    std::vector<std::string_view> parts;
    for (size_t dot; (dot = text.find('.')) != text.npos; text.remove_prefix(dot + 1))
        parts.push_back(text.substr(0, dot));
    parts.push_back(text);
    return parts;
}

std::optional<uint64_t> readNumber(std::string_view text)
{
    uint64_t number = 0;
    if (!consistsOf(text, DIGITS) || (text.size() > 1 && text.front() == '0') ||
        std::from_chars(text.data(), text.data() + text.size(), number).ec != std::errc())
        return std::nullopt;
    return number;
}

std::optional<Version> readVersion(std::string_view text)
{
    static const std::string WORD = std::string(DIGITS) + std::string(LETTERS) + "-";
    if (text.size() > LONGEST_VERSION)
        return std::nullopt;
    if (const size_t plus = text.find('+'); plus != text.npos)
    {
        if (!std::ranges::all_of(split(text.substr(plus + 1)), [](std::string_view part) { return consistsOf(part, WORD); }))
            return std::nullopt;
        text = text.substr(0, plus);
    }
    const size_t dash = text.find('-');
    const std::vector<std::string_view> numbers = split(text.substr(0, dash));
    Version version;
    if (numbers.size() != version.numbers.size())
        return std::nullopt;
    for (size_t i = 0; i < numbers.size(); ++i)
    {
        const std::optional<uint64_t> number = readNumber(numbers[i]);
        if (!number)
            return std::nullopt;
        version.numbers[i] = *number;
    }
    if (dash == text.npos)
        return version;
    for (const std::string_view part : split(text.substr(dash + 1)))
    {
        const std::optional<uint64_t> number = readNumber(part);
        if (!consistsOf(part, WORD) || (consistsOf(part, DIGITS) && !number))
            return std::nullopt;
        version.prerelease.push_back(number ? Identifier(*number) : Identifier(std::string(part)));
    }
    return version;
}

std::strong_ordering compare(const Version & one, const Version & other)
{
    if (const auto order = one.numbers <=> other.numbers; order != 0)
        return order;
    if (one.prerelease.empty() || other.prerelease.empty())
        return one.prerelease.empty() <=> other.prerelease.empty();
    return one.prerelease <=> other.prerelease;
}

bool isBeta(const Version & version)
{
    return !version.prerelease.empty() && version.prerelease.front() == Identifier("beta");
}

const nlohmann::json * findObject(const nlohmann::json & json, const std::string & name)
{
    const auto found = json.find(name);
    return found != json.end() && found->is_object() ? &*found : nullptr;
}

std::string textIn(const nlohmann::json & json, const char * name)
{
    const auto found = json.find(name);
    return found != json.end() && found->is_string() ? found->get<std::string>() : std::string();
}

model::Error damaged()
{
    return {model::ErrorCode::Corrupt, "the list of versions is damaged"};
}
}

bool isNewer(std::string_view version, std::string_view than)
{
    const std::optional<Version> one = readVersion(version), other = readVersion(than);
    return one && other && compare(*one, *other) > 0;
}

bool looksForUpdates(std::string_view version)
{
    const std::optional<Version> read = readVersion(version);
    return read && read->numbers != std::array<uint64_t, 3>{} && (read->prerelease.empty() || isBeta(*read));
}

std::optional<std::string> siteOf(std::string_view address)
{
    static const std::string HOST = std::string(DIGITS) + std::string(LETTERS) + ".-";
    static const std::string PATH = HOST + "_~/+?=#";
    if (!address.starts_with(SCHEME) || address.size() > LONGEST_ADDRESS)
        return std::nullopt;
    address.remove_prefix(SCHEME.size());
    const size_t end = std::min(address.find('/'), address.size());
    const std::string_view site = address.substr(0, end), path = address.substr(end);
    const size_t colon = std::min(site.find(':'), site.size());
    if (!consistsOf(site.substr(0, colon), HOST) || (colon < site.size() && !consistsOf(site.substr(colon + 1), DIGITS)) ||
        (!path.empty() && !consistsOf(path, PATH)))
        return std::nullopt;
    std::string result(site);
    std::ranges::transform(result, result.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; });
    return result;
}

model::Result<std::optional<NewVersion>> findNewVersion(std::string_view text, const InstalledVersion & installed)
{
    const nlohmann::json json = nlohmann::json::parse(text, nullptr, false);
    const std::optional<Version> own = readVersion(installed.version);
    if (!json.is_object() || !json.contains("format") || json["format"] != FORMAT || !own)
        return std::unexpected(damaged());
    std::optional<NewVersion> newest;
    bool is_damaged = false;
    const auto look = [&](const char * channel, bool allows_beta) {
        const nlohmann::json * const platforms = findObject(json, channel);
        const nlohmann::json * const entry = platforms ? findObject(*platforms, installed.platform) : nullptr;
        if (!entry)
            return;
        NewVersion found{textIn(*entry, "version"), textIn(*entry, "page")};
        const std::optional<Version> version = readVersion(found.version);
        const std::optional<std::string> site = siteOf(found.page);
        if (!version || (!version->prerelease.empty() && !allows_beta) || !site || (site != siteOf(RELEASES) && site != siteOf(installed.address)))
            is_damaged = true;
        else if (isNewer(found.version, newest ? newest->version : installed.version))
            newest = std::move(found);
    };
    if (!own->prerelease.empty())
        look("beta", true);
    look("final", false);
    if (!newest && is_damaged)
        return std::unexpected(damaged());
    return newest;
}

bool isCheckDue(std::optional<bool> allowed, int64_t last_unix_time, int64_t unix_now)
{
    return allowed.value_or(false) && (last_unix_time > unix_now || unix_now - last_unix_time >= DAY_SECONDS);
}
}
