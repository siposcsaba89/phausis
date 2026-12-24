#include "tools.h"

#include <algorithm>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <common/program.h>
#include <core/file_system.h>
#include <log/log.h>

namespace mcp
{
namespace
{
using core::ArgumentInfo;
using core::ArgumentType;

const size_t MAX_PICTURE = 8 << 20;

std::string describe(const ArgumentInfo & info)
{
    std::string text = info.description;
    // Not as a limit in the schema: a photo can have a measured value outside, and sending it back is allowed.
    if (info.param && info.min && info.max)
        text += std::format(", {} to {}", *info.min, *info.max);
    return text;
}

Json schemaOf(const ArgumentInfo & info);

Json objectSchema(const std::vector<ArgumentInfo> & fields)
{
    Json schema{{"type", "object"}};
    Json required = Json::array();
    for (const ArgumentInfo & field : fields)
    {
        schema["properties"][field.name] = schemaOf(field);
        if (field.required)
            required.push_back(field.name);
    }
    if (!required.empty())
        schema["required"] = std::move(required);
    schema["additionalProperties"] = false;
    return schema;
}

Json numberLimit(double limit, ArgumentType type)
{
    return type == ArgumentType::Integer ? Json(static_cast<int64_t>(limit)) : Json(limit);
}

Json schemaOf(const ArgumentInfo & info)
{
    Json schema;
    switch (info.type)
    {
    case ArgumentType::Integer: schema["type"] = "integer"; break;
    case ArgumentType::Number: schema["type"] = "number"; break;
    case ArgumentType::Boolean: schema["type"] = "boolean"; break;
    case ArgumentType::Text:
    case ArgumentType::Photo:
    case ArgumentType::Source:
    case ArgumentType::Folder: schema["type"] = "string"; break;
    case ArgumentType::List:
        schema["type"] = "array";
        schema["items"] = schemaOf(info.content.front());
        if (info.min_items > 0)
            schema["minItems"] = info.min_items;
        if (info.max_items > 0)
            schema["maxItems"] = info.max_items;
        break;
    case ArgumentType::Object: schema = objectSchema(info.content); break;
    }
    if (info.min && !info.param)
        schema["minimum"] = numberLimit(*info.min, info.type);
    if (info.max && !info.param)
        schema["maximum"] = numberLimit(*info.max, info.type);
    if (!info.allowed.empty())
        schema["enum"] = info.allowed;
    if (const std::string description = describe(info); !description.empty())
        schema["description"] = description;
    return schema;
}

std::string toBase64(const core::Value::Bytes & bytes)
{
    static constexpr std::string_view DIGITS = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string text;
    text.reserve((bytes.size() + 2) / 3 * 4);
    for (size_t i = 0; i < bytes.size(); i += 3)
    {
        const size_t count = std::min<size_t>(3, bytes.size() - i);
        uint32_t block = 0;
        for (size_t k = 0; k < 3; ++k)
            block = block << 8 | (k < count ? std::to_integer<uint32_t>(bytes[i + k]) : 0);
        for (size_t k = 0; k < 4; ++k)
            text += k <= count ? DIGITS[block >> (18 - 6 * k) & 63] : '=';
    }
    return text;
}

Json textContent(const Json & json)
{
    return {{"type", "text"}, {"text", common::toText(json)}};
}

Json imageContent(const core::Value::Bytes & bytes, const Json & mime_type)
{
    return {{"type", "image"}, {"data", toBase64(bytes)}, {"mimeType", mime_type}};
}

/// Each picture comes after the name of its file.
void takePictures(const core::Value::List & pictures, Json & data, Json & content)
{
    for (size_t i = 0; i < pictures.size(); ++i)
        if (const core::Value * image = pictures[i].find("image"))
        {
            content.push_back(textContent({{"file", data[i]["file"]}}));
            content.push_back(imageContent(std::get<core::Value::Bytes>(image->data), data[i]["mime_type"]));
            data[i].erase("image");
        }
}

Json errorResult(Json error)
{
    Json data{{"error", std::move(error)}};
    Json content = Json::array({textContent(data)});
    return {{"content", std::move(content)}, {"structuredContent", std::move(data)}, {"isError", true}};
}

Json describeError(const model::Error & error)
{
    logging::warning("The tool failed: {} ({})", error.message, common::nameOf(error.code));
    return {{"code", common::nameOf(error.code)}, {"message", error.message}};
}
}

bool isOffered(const core::CommandInfo & command)
{
    return !command.needs_confirmation;
}

Json describeTools()
{
    Json tools = Json::array();
    for (const core::CommandInfo & command : core::commandList())
        if (isOffered(command))
            tools.push_back({
                {"name", command.name},
                {"description", command.description},
                {"inputSchema", objectSchema(command.arguments)},
                {"annotations", {{"readOnlyHint", command.read_only}, {"destructiveHint", command.destructive},
                    {"openWorldHint", false}}},
            });
    return tools;
}

Json toolResult(core::Value value)
{
    Json content = Json::array();
    Json data = common::toJson(value);
    Json text = data;
    if (const core::Value * image = value.find("image"))
    {
        const auto & bytes = std::get<core::Value::Bytes>(image->data);
        if (bytes.size() > MAX_PICTURE)
            return toolError({model::ErrorCode::InvalidValue, "the picture is too large to send, use a smaller longest_side"});
        content.push_back(imageContent(bytes, data["mime_type"]));
        data.erase("image");
        text = data;
        text.erase("histogram");
    }
    if (const core::Value * pictures = value.find("pictures"))
    {
        takePictures(std::get<core::Value::List>(pictures->data), data["pictures"], content);
        text = data;
    }
    content.push_back(textContent(text));
    return {{"content", std::move(content)}, {"structuredContent", std::move(data)}, {"isError", false}};
}

Json toolError(const model::Error & error)
{
    return errorResult(describeError(error));
}

Json pathError(const model::Error & error, const std::vector<std::filesystem::path> & allowed)
{
    Json description = describeError(error);
    description["allowed_folders"] = Json::array();
    for (const std::filesystem::path & folder : allowed)
        description["allowed_folders"].push_back(core::toUtf8(folder));
    return errorResult(std::move(description));
}
}
