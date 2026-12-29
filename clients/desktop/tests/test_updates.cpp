#include <format>
#include <string>
#include <gtest/gtest.h>
#include <logic/updates.h>

using namespace desktop;

namespace
{
const std::string ADDRESS = "https://example.org/latest.json";

std::string entry(const std::string & version, const std::string & page = "https://github.com/someone/program/releases/tag/new")
{
    return std::format(R"({{"linux": {{"version": "{}", "page": "{}"}}}})", version, page);
}

std::string file(const std::string & beta, const std::string & final_version)
{
    return std::format(R"({{"format": 1, "signature": [1], "beta": {}, "final": {}}})", beta, final_version);
}

std::string offered(const std::string & text, const std::string & installed)
{
    const auto found = findNewVersion(text, {installed, "linux", ADDRESS});
    return !found ? "damaged" : *found ? (*found)->version : "";
}
}

TEST(Updates, VersionsHaveTheOrderOfSemVer)
{
    const char * const versions[] = {"1.0.0-1", "1.0.0-alpha", "1.0.0-alpha.1", "1.0.0-alpha.beta", "1.0.0-beta", "1.0.0-beta.2", "1.0.0-beta.11",
        "1.0.0-rc.1", "1.0.0", "1.0.1-beta.1", "1.0.1", "1.2.0", "1.10.0", "2.0.0"};
    for (size_t i = 0; i < std::size(versions); ++i)
        for (size_t j = 0; j < std::size(versions); ++j)
            EXPECT_EQ(isNewer(versions[i], versions[j]), i > j) << versions[i] << " " << versions[j];
    EXPECT_FALSE(isNewer("1.0.0+2", "1.0.0+1"));
    for (const char * wrong : {"", "2", "2.0", "2.0.0.0", "v2.0.0", "02.0.0", "2.0.0-", "2.0.0-beta..1", "2.0.0-beta.01", "2.0.0 ", "2.0.-1",
             "99999999999999999999.0.0", "2.0.0-<b>", "2.0.0+"})
        EXPECT_FALSE(isNewer(wrong, "1.0.0")) << wrong;
}

TEST(Updates, DailyBuildsNeverLook)
{
    for (const char * version : {"1.0.0", "1.0.0-beta.1"})
        EXPECT_TRUE(looksForUpdates(version)) << version;
    for (const char * version : {"0.0.0-dev", "0.0.0", "1.0.0-alpha.4", "0.0.0-dev (1857360)", ""})
        EXPECT_FALSE(looksForUpdates(version)) << version;
}

TEST(Updates, ABetaFollowsBothAndAFinalVersionOnlyFinalOnes)
{
    EXPECT_EQ(offered(file(entry("1.0.0-beta.10"), entry("0.9.0")), "1.0.0-beta.9"), "1.0.0-beta.10");
    EXPECT_EQ(offered(file(entry("1.0.0-beta.10"), entry("1.0.0")), "1.0.0-beta.9"), "1.0.0");
    EXPECT_EQ(offered(file(entry("1.1.0-beta.1"), entry("1.0.0")), "1.0.0-beta.9"), "1.1.0-beta.1");
    EXPECT_EQ(offered(file(entry("1.1.0-beta.1"), entry("1.0.0")), "1.0.0"), "");
    EXPECT_EQ(offered(file(entry("1.1.0-beta.1"), entry("1.0.1")), "1.0.0"), "1.0.1");
    EXPECT_EQ(offered(file("{}", entry("1.0.1-beta.1")), "1.0.0"), "damaged");
    EXPECT_EQ(offered(R"({"format": 1, "final": {"windows": {"version": "3.0.0", "page": "https://github.com/a"}}})", "1.0.0"), "");
}

TEST(Updates, DamagedAndHostileAnswersOfferNothing)
{
    for (const std::string text : {"", "<html>", "[]", "{}", "null", R"({"format": 2})", R"({"format": "1"})", "{\"format\": 1, \"beta\": \"\xff\"}",
             R"({"format": 1, "final": )"})
        EXPECT_EQ(offered(text, "1.0.0"), "damaged") << text;
    EXPECT_EQ(offered(std::string(60000, '['), "1.0.0"), "damaged");
    for (const char * text : {R"({"format": 1})", R"({"format": 1, "final": 5})", R"({"format": 1, "final": {"linux": []}})"})
        EXPECT_EQ(offered(text, "1.0.0"), "") << text;
    EXPECT_EQ(offered(R"({"format": 1, "final": {"linux": {"version": 2, "page": null}}})", "1.0.0"), "damaged");
    for (const char * page : {"", "http://github.com/a", "https://github.com.evil.org/a", "https://evil.org/github.com", "https://github.com@evil.org/a",
             "https://evil.org\\\\@github.com/", "file:///etc/passwd", "https://github.com:1/a", "https://github.com/a b", "https://github.com/$(id)",
             "https://github.com/a;id", "https://github.com/a&calc", "https://github.com?a", "https://sub.example.org/", "javascript:alert(1)", "https://"})
        EXPECT_EQ(offered(file("{}", entry("2.0.0", page)), "1.0.0"), "damaged") << page;
    for (const char * page : {"https://example.org/new", "https://GitHub.com/someone/program/releases/tag/v2.0.0-beta.1"})
        EXPECT_EQ(offered(file("{}", entry("2.0.0", page)), "1.0.0"), "2.0.0") << page;
    EXPECT_EQ(offered(file(entry("9.0.0", "https://evil.org/"), entry("1.0.0")), "1.0.0-beta.1"), "1.0.0");
}

TEST(Updates, AreLookedForOnceADayAfterTheUserHasAllowedIt)
{
    constexpr int64_t NOW = 1'800'000'000, HOUR = 3600;
    EXPECT_FALSE(isCheckDue(std::nullopt, 0, NOW));
    EXPECT_FALSE(isCheckDue(false, 0, NOW));
    EXPECT_TRUE(isCheckDue(true, 0, NOW));
    EXPECT_FALSE(isCheckDue(true, NOW - 23 * HOUR, NOW));
    EXPECT_TRUE(isCheckDue(true, NOW - 24 * HOUR, NOW));
    EXPECT_TRUE(isCheckDue(true, NOW + HOUR, NOW));
}
