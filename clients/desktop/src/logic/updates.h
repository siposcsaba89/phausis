#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <model/error.h>

namespace desktop
{
struct NewVersion
{
    std::string version;
    std::string page;

    bool operator==(const NewVersion &) const = default;
};

struct InstalledVersion
{
    std::string version;
    std::string platform;
    std::string address;
};

bool isNewer(std::string_view version, std::string_view than);
bool looksForUpdates(std::string_view version);
std::optional<std::string> siteOf(std::string_view address);
model::Result<std::optional<NewVersion>> findNewVersion(std::string_view text, const InstalledVersion & installed);
bool isCheckDue(std::optional<bool> allowed, int64_t last_unix_time, int64_t unix_now);
}
