#include "help.h"

#include <algorithm>
#include <cctype>
#include <format>
#include "call.h"

namespace cli
{
namespace
{
using core::ArgumentInfo;
using core::ArgumentType;

std::string placeholder(const ArgumentInfo & info)
{
    switch (info.type)
    {
    case ArgumentType::Integer:
    case ArgumentType::Number: return "NUMBER";
    case ArgumentType::Boolean: return "";
    case ArgumentType::Text: return "TEXT";
    case ArgumentType::Photo: return "PHOTO";
    case ArgumentType::Folder: return "FOLDER";
    case ArgumentType::Source: return "SOURCE";
    case ArgumentType::List: return placeholder(info.content.front());
    case ArgumentType::Object:
    {
        std::string result;
        for (const ArgumentInfo & field : info.content)
            result += (result.empty() ? "" : ",") + field.name;
        return result;
    }
    }
    return "";
}

std::string limitsOf(const ArgumentInfo & info)
{
    std::string result;
    if (info.min && info.max)
        result = std::format("{} to {}", *info.min, *info.max);
    else if (info.min)
        result = std::format("from {}", *info.min);
    for (const std::string_view name : info.allowed)
        result += (result.empty() ? "" : ", ") + std::string(name);
    if (info.type == ArgumentType::List)
    {
        const std::string content = limitsOf(info.content.front());
        result = (info.max_items > 0 ? std::format("can be given up to {} times", info.max_items) : "can be given several times") + (content.empty() ? "" : ": " + content);
    }
    return result;
}

std::string describe(const Option & option)
{
    const ArgumentInfo & info = *option.argument;
    std::string text = std::format("  --{}{}", info.name, info.type == ArgumentType::Boolean ? "[=false]" : " " + placeholder(info));
    text += std::format("\n      {}", info.description);
    if (const std::string limits = limitsOf(info); !limits.empty())
        text += std::format(" ({})", limits);
    return text + "\n";
}

/// The required arguments, without their option as far as possible. A list takes all values behind it.
std::string requiredValues(const std::vector<Option> & options)
{
    std::string text;
    bool after_list = false;
    for (const Option & option : options)
    {
        const ArgumentInfo & info = *option.argument;
        if (!info.required || option.parent)
            continue;
        std::string name = info.name;
        std::ranges::transform(name, name.begin(), [](unsigned char c) { return char(std::toupper(c)); });
        text += after_list ? std::format(" --{} {}", info.name, name) : " " + name;
        if (info.type == ArgumentType::List)
        {
            text += " ...";
            after_list = true;
        }
    }
    return text;
}
}

std::string helpText(const core::CommandInfo * command)
{
    if (!command)
    {
        std::string text = "Usage: pixellight-cli COMMAND [VALUE ...] [--option VALUE ...]\n\nCommands:\n";
        for (const core::CommandInfo * info : allCommands())
            text += std::format("  {:<30}{}\n", info->name, info->description);
        return text + "\n  --version                     shows the version of PixelLight\n\nFor every command:\n"
            "  --help                        shows its options\n"
            "  --json                        writes the result as JSON\n"
            "  --output FILE                 writes the picture of render_preview to a new file, and those of preview_new_photos to a "
            "new folder\n"
            "\nEdits are saved next to the photo. Jobs live as long as the program, so a command that starts one waits for "
            "its end, and undo_group finds no change of an earlier call.\n"
            "Exit codes: 0 done, 1 failed, 2 wrong use, 3 PixelLight is running in another process.\n";
    }
    std::string text = std::format("{}\n\nUsage: pixellight-cli {}", command->description, command->name);
    const std::vector<Option> options = optionsOf(*command);
    text += requiredValues(options) + (options.empty() ? "\n" : " [--option VALUE ...]\n\n");
    for (const Option & option : options)
        text += describe(option);
    if (command->needs_confirmation)
        text += std::format("  --{}\n      Without it nothing happens\n", CONFIRMATION);
    return text;
}
}
