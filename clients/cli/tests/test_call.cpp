#include <gtest/gtest.h>
#include "call.h"
#include "help.h"

using core::Value;

TEST(Call, ValuesAndOptionsBecomeArguments)
{
    const auto call = cli::parseCall({"set-params", "a.cr2", "--exposure", "-1.5", "--white-balance-mode=as_shot",
        "--tone_curve", "0,0.1", "--tone_curve", "1,0.9", "--json"});
    ASSERT_TRUE(call) << call.error().message;
    EXPECT_EQ(call->command, core::findCommand("set_params"));
    EXPECT_TRUE(call->json);
    const Value::List curve{Value::Object{{"x", 0.0}, {"y", 0.1}}, Value::Object{{"x", 1.0}, {"y", 0.9}}};
    EXPECT_EQ(call->arguments, (Value::Object{{"params", Value::Object{{"exposure", -1.5},
        {"white_balance_mode", "as_shot"}, {"tone_curve", curve}}}, {"photo", "a.cr2"}}));

    const auto exported = cli::parseCall({"export_start", "a", "b", "--folder", "out", "--replace", "--quality", "90"});
    ASSERT_TRUE(exported) << exported.error().message;
    EXPECT_EQ(exported->arguments, (Value::Object{{"folder", "out"}, {"replace", true}, {"quality", 90},
        {"photos", Value::List{"a", "b"}}}));
    EXPECT_EQ(cli::parseCall({"set_tone_curve", "a", ""})->arguments,
        (Value::Object{{"photo", "a"}, {"points", Value::List()}}));
}

TEST(Call, RejectsMistakes)
{
    for (const std::vector<std::string> & words : std::vector<std::vector<std::string>>{{"photo.cr2", "out.jpg"},
             {"undo", "a", "b"}, {"undo", "--unknown", "1"}, {"undo", "--photo"}, {"undo", "--photo", "a", "--photo", "b"},
             {"set_params", "a", "--exposure", "bright"}, {"render_preview", "a", "12x"},
             {"render_preview", "a", "100", "--region", "0,0,1"}, {"render_preview", "a", "100", "--region", "0,0,1,1,1"}})
        EXPECT_FALSE(cli::parseCall(words)) << words[0] << " " << words.size();
}

TEST(Call, RecyclingNeedsAnOptionOfItsOwn)
{
    EXPECT_FALSE(cli::parseCall({"recycle_photos", "a"})->confirmed);
    EXPECT_TRUE(cli::parseCall({"recycle_photos", "a", "--yes"})->confirmed);
    EXPECT_FALSE(cli::parseCall({"undo", "a", "--yes"}));
}

TEST(Call, HelpNamesEveryArgument)
{
    for (const core::CommandInfo * command : cli::allCommands())
    {
        EXPECT_NE(cli::helpText(nullptr).find(command->name), std::string::npos);
        for (const cli::Option & option : cli::optionsOf(*command))
            EXPECT_NE(cli::helpText(command).find("--" + option.argument->name), std::string::npos) << command->name;
    }
}
