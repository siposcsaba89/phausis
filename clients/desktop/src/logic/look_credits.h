#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace desktop
{
/// A photo that a shipped camera look was made from.
struct LookCredit
{
    std::string author;
    std::string look; /// the first one that used it
    std::string licence; /// such as CC BY-SA 4.0
    std::string page; /// a web address

    bool operator==(const LookCredit &) const = default;
};

/// Each photo once, by author. Files that cannot be read are left out.
std::vector<LookCredit> readLookCredits(const std::filesystem::path & profiles);
/// The web address of a licence, or nothing.
std::string pageOfLicence(const std::string & licence);
}
