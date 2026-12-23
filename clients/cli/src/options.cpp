#include "options.h"

#include <charconv>
#include <format>
#include <string_view>
#include <core/file_system.h>
#include <core/param_list.h>

namespace cli
{
namespace
{
std::unexpected<model::Error> invalid(std::string message)
{
    return std::unexpected(model::Error{model::ErrorCode::InvalidValue, std::move(message)});
}

template <typename T>
std::optional<T> toNumber(std::string_view text)
{
    T number;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    return error == std::errc() && end == text.data() + text.size() ? std::optional(number) : std::nullopt;
}

model::Result<std::pair<model::ParamId, model::ParamValue>> parseSetting(std::string_view text)
{
    const size_t equals = text.find('=');
    if (equals == std::string_view::npos)
        return invalid(std::format("\"{}\" must have the form name=value", text));
    const std::string_view name = text.substr(0, equals), value = text.substr(equals + 1);
    const core::ParamInfo * info = core::findParam(name);
    if (!info || info->type == core::ParamType::Curve)
        return invalid(std::format("there is no setting \"{}\"", name));
    if (info->type != core::ParamType::Number)
        return std::pair(info->id, model::ParamValue(std::string(value)));
    const auto number = toNumber<float>(value);
    if (!number)
        return invalid(std::format("{} must be a number", name));
    return std::pair(info->id, model::ParamValue(*number));
}
}

model::Result<Options> parseOptions(const std::vector<std::filesystem::path> & arguments)
{
    Options options;
    std::vector<std::filesystem::path> files;
    for (size_t i = 0; i < arguments.size(); ++i)
    {
        const std::string option = core::toUtf8(arguments[i]);
        if (!option.starts_with("--"))
        {
            files.push_back(arguments[i]);
            continue;
        }
        if (option != "--width" && option != "--profile" && option != "--profiles" && option != "--set")
            return invalid(std::format("unknown option {}", option));
        if (++i == arguments.size())
            return invalid(std::format("{} needs a value", option));
        const std::string value = core::toUtf8(arguments[i]);
        if (option == "--profiles")
            options.profiles = arguments[i];
        else if (option == "--profile")
            options.settings.emplace_back(model::ParamId::profile, value);
        else if (option == "--width")
        {
            options.width = toNumber<int32_t>(value);
            if (!options.width || *options.width < 1)
                return invalid("the width must be a whole number from 1");
        }
        else
        {
            auto setting = parseSetting(value);
            if (!setting)
                return std::unexpected(setting.error());
            options.settings.push_back(std::move(*setting));
        }
    }
    if (files.size() != 2)
        return invalid("one photo and one output file are needed");
    options.input = files[0];
    options.output = files[1];
    return options;
}

std::string usage()
{
    std::string text =
        "Usage: pixellight-cli PHOTO OUTPUT.jpg [options]\n"
        "Renders a raw photo with its saved edit. The edit is not changed, and an existing output file is kept.\n"
        "  --width PIXELS        default: the size of the photo\n"
        "  --profile NAME@VERSION\n"
        "  --profiles PATH       folder or file, default: the folder \"profiles\" next to the program\n"
        "  --set NAME=VALUE      can be given several times:\n";
    for (const core::ParamInfo & info : core::paramList())
    {
        if (const auto * range = std::get_if<core::NumberRange>(&info.limits))
            text += std::format("      {:<20}{} to {} {}\n", info.name, range->min, range->max, info.unit);
        else if (const auto * names = std::get_if<std::vector<std::string_view>>(&info.limits))
        {
            text += std::format("      {:<20}", info.name);
            for (size_t i = 0; i < names->size(); ++i)
                text += (i > 0 ? " or " : "") + std::string((*names)[i]);
            text += "\n";
        }
    }
    return text;
}
}
