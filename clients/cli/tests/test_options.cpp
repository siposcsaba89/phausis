#include <gtest/gtest.h>
#include "options.h"

using cli::parseOptions;
using model::ParamId;

TEST(Options, ReadsEverything)
{
    const auto options = parseOptions({"in.cr2", "--set", "exposure=-1.5", L"k\u00e9p.jpg", "--width", "900", "--profile",
        "camera-auto@1", "--profiles", "folder", "--set", "white_balance_mode=as_shot"});
    ASSERT_TRUE(options);
    EXPECT_EQ(options->input, "in.cr2");
    EXPECT_EQ(options->output, L"k\u00e9p.jpg");
    EXPECT_EQ(options->width, 900);
    EXPECT_EQ(options->profiles, "folder");
    using Setting = std::pair<ParamId, model::ParamValue>;
    EXPECT_EQ(options->settings, (std::vector<Setting>{{ParamId::exposure, -1.5f}, {ParamId::profile, "camera-auto@1"},
        {ParamId::white_balance_mode, "as_shot"}}));
}

TEST(Options, RejectsMistakes)
{
    for (const std::vector<std::filesystem::path> & arguments : std::vector<std::vector<std::filesystem::path>>{{}, {"in"}, {"in", "out", "more"},
             {"in", "out", "--width"}, {"in", "out", "--width", "0"}, {"in", "out", "--width", "12x"}, {"in", "out", "--unknown", "1"},
             {"in", "out", "--set", "exposure"}, {"in", "out", "--set", "exposure=bright"}, {"in", "out", "--set", "sharpness=1"},
             {"in", "out", "--set", "tone_curve=1"}})
        EXPECT_FALSE(parseOptions(arguments)) << arguments.size();
}

TEST(Options, UsageNamesTheSettings)
{
    for (const char * name : {"exposure", "shadows", "temperature", "tint", "white_balance_mode"})
        EXPECT_NE(cli::usage().find(name), std::string::npos) << name;
}
