#include "call.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <utility>

namespace cli
{
namespace
{
using core::ArgumentInfo;
using core::ArgumentType;
using core::Value;

std::unexpected<model::Error> invalid(std::string message)
{
    return std::unexpected(model::Error{model::ErrorCode::InvalidValue, std::move(message)});
}

const std::vector<core::CommandInfo> & ownCommands()
{
    static const std::vector<core::CommandInfo> list{
        {LIST_MCP_FOLDERS, "The folders that AI programs can use through MCP", {}, nullptr, true},
        {ALLOW_MCP_FOLDER, "Lets AI programs use a folder and everything in it",
            {{"folder", "The folder", ArgumentType::Folder}}, nullptr},
        {REMOVE_MCP_FOLDER, "Takes a folder away from AI programs",
            {{"folder", "The folder", ArgumentType::Folder}}, nullptr},
        {PROBLEM_REPORT, "Writes the logs, crash files and settings into one ZIP file for the person who looks into a problem. "
            "Names of people and folders are replaced, and nothing is sent",
            {{"folder", "Where the file goes, or else the desktop", ArgumentType::Folder, false},
                {"photo", "A photo that goes with its edits into the file as it is", ArgumentType::Photo, false}}, nullptr, true},
        {BACK_UP, "Writes the presets, the learned looks, the list of imported photos, the settings and the edits that are not beside "
            "their photos into one ZIP file", {{"folder", "Where the file goes", ArgumentType::Folder}}, nullptr, true},
        {RESTORE_BACKUP, "Adds what is missing here from a backup. What is there already stays",
            {{"file", "The ZIP file", ArgumentType::Text},
                {"settings", "true takes the settings too, except what belongs to one computer", ArgumentType::Boolean, false}}, nullptr},
    };
    return list;
}

template <typename T>
std::optional<T> toNumber(std::string_view text)
{
    if (text.starts_with('+'))
        text.remove_prefix(1);
    T number;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    return error == std::errc() && end == text.data() + text.size() ? std::optional(number) : std::nullopt;
}

model::Result<Value> convert(const ArgumentInfo & info, const std::string & text, const std::string & name)
{
    switch (info.type)
    {
    case ArgumentType::Integer:
        if (const auto number = toNumber<int64_t>(text))
            return *number;
        return invalid(name + " must be a whole number");
    case ArgumentType::Number:
        if (const auto number = toNumber<double>(text))
            return *number;
        return invalid(name + " must be a number");
    case ArgumentType::Boolean:
        if (text == "true" || text == "false")
            return text == "true";
        return invalid(name + " must be true or false");
    case ArgumentType::Text:
    case ArgumentType::Photo:
    case ArgumentType::Source:
    case ArgumentType::Folder: return text;
    case ArgumentType::Object:
    {
        Value::Object object;
        size_t start = 0;
        for (const ArgumentInfo & field : info.content)
        {
            if (start > text.size())
                return invalid(std::format("{} needs {} values with commas between them", name, info.content.size()));
            const size_t end = std::min(text.find(',', start), text.size());
            auto value = convert(field, text.substr(start, end - start), name + "." + field.name);
            if (!value)
                return value;
            object.push_back({field.name, std::move(*value)});
            start = end + 1;
        }
        if (start <= text.size())
            return invalid(std::format("{} needs {} values with commas between them", name, info.content.size()));
        return object;
    }
    case ArgumentType::List: break;
    }
    return invalid(name + " cannot be given on the command line");
}

Value * findField(Value::Object & object, std::string_view name)
{
    const auto it = std::ranges::find(object, name, &Value::Field::name);
    return it == object.end() ? nullptr : &it->value;
}

model::Result<void> add(Value::Object & arguments, const Option & option, const std::string & text)
{
    const ArgumentInfo & info = *option.argument;
    if (option.parent && !findField(arguments, option.parent->name))
        arguments.push_back({option.parent->name, Value::Object()});
    Value::Object & target = option.parent ?
        std::get<Value::Object>(findField(arguments, option.parent->name)->data) : arguments;
    Value * existing = findField(target, info.name);
    if (info.type != ArgumentType::List)
    {
        if (existing)
            return invalid(info.name + " is given twice");
        auto value = convert(info, text, info.name);
        if (!value)
            return std::unexpected(value.error());
        target.push_back({info.name, std::move(*value)});
        return {};
    }
    if (!existing)
    {
        target.push_back({info.name, Value::List()});
        existing = &target.back().value;
    }
    if (text.empty())
        return {};
    auto item = convert(info.content.front(), text, info.name);
    if (!item)
        return std::unexpected(item.error());
    std::get<Value::List>(existing->data).push_back(std::move(*item));
    return {};
}

model::Result<void> addUnnamed(Call & call, std::span<const std::string> values)
{
    for (const Option & option : optionsOf(*call.command))
    {
        const ArgumentInfo & info = *option.argument;
        if (values.empty())
            return {};
        if (option.parent || !info.required || findField(call.arguments, info.name))
            continue;
        const size_t count = info.type == ArgumentType::List ? values.size() : 1;
        for (const std::string & value : values.first(count))
            if (auto added = add(call.arguments, option, value); !added)
                return added;
        values = values.subspan(count);
    }
    return values.empty() ? model::Result<void>() : invalid(std::format("\"{}\" is one value too many", values.front()));
}

std::string withUnderscores(std::string_view name)
{
    std::string result(name);
    std::ranges::replace(result, '-', '_');
    return result;
}
}

std::vector<const core::CommandInfo *> allCommands()
{
    std::vector<const core::CommandInfo *> result;
    for (const auto * list : {&core::commandList(), &ownCommands()})
        for (const core::CommandInfo & command : *list)
            result.push_back(&command);
    return result;
}

std::vector<Option> optionsOf(const core::CommandInfo & command)
{
    std::vector<Option> result;
    for (const ArgumentInfo & argument : command.arguments)
    {
        if (argument.type == ArgumentType::Object && std::ranges::none_of(argument.content, &ArgumentInfo::required))
            for (const ArgumentInfo & field : argument.content)
                result.push_back({&field, &argument});
        else
            result.push_back({&argument});
    }
    return result;
}

model::Result<Call> parseCall(const std::vector<std::string> & words)
{
    Call call;
    if (words.empty() || words[0] == "--help" || words[0] == "help")
    {
        call.help = true;
        return call;
    }
    const auto commands = allCommands();
    const auto command = std::ranges::find(commands, withUnderscores(words[0]), &core::CommandInfo::name);
    if (command == commands.end())
        return invalid(std::format("there is no command \"{}\"", words[0]));
    call.command = *command;

    const std::vector<Option> options = optionsOf(*call.command);
    std::vector<std::string> unnamed;
    for (size_t i = 1; i < words.size(); ++i)
    {
        const std::string & word = words[i];
        if (!word.starts_with("--"))
        {
            unnamed.push_back(word);
            continue;
        }
        const size_t equals = word.find('=');
        const std::string name = withUnderscores(std::string_view(word).substr(2, equals == word.npos ? equals : equals - 2));
        if (name == "help" || name == "json")
        {
            (name == "help" ? call.help : call.json) = true;
            continue;
        }
        if (name == CONFIRMATION && call.command->needs_confirmation)
        {
            call.confirmed = true;
            continue;
        }
        const auto option = std::ranges::find(options, name, [](const Option & o) { return o.argument->name; });
        if (option == options.end() && name != "output")
            return invalid(std::format("{} has no option --{}", call.command->name, name));
        std::string value = "true";
        if (equals != word.npos)
            value = word.substr(equals + 1);
        else if (option == options.end() || option->argument->type != ArgumentType::Boolean)
        {
            if (++i == words.size())
                return invalid(std::format("--{} needs a value", name));
            value = words[i];
        }
        if (option == options.end())
            call.output = value;
        else if (const auto added = add(call.arguments, *option, value); !added)
            return std::unexpected(added.error());
    }
    if (call.help)
        return call;
    if (const auto added = addUnnamed(call, unnamed); !added)
        return std::unexpected(added.error());
    return call;
}
}
