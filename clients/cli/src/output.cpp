#include "output.h"

#include <algorithm>
#include <cstdint>
#include <format>
#include <optional>

namespace cli
{
namespace
{
using core::Value;

const size_t MAX_NUMBERS = 16;

std::optional<std::string> onOneLine(const Value & value)
{
    if (std::holds_alternative<std::monostate>(value.data))
        return "-";
    if (const bool * flag = std::get_if<bool>(&value.data))
        return *flag ? "yes" : "no";
    if (const int64_t * number = std::get_if<int64_t>(&value.data))
        return std::format("{}", *number);
    if (const double * number = std::get_if<double>(&value.data))
        return std::format("{}", *number);
    if (const std::string * text = std::get_if<std::string>(&value.data))
        return *text;
    if (const Value::Bytes * bytes = std::get_if<Value::Bytes>(&value.data))
        return std::format("{} bytes", bytes->size());
    if (const Value::Object * object = std::get_if<Value::Object>(&value.data); object && object->empty())
        return "none";
    if (const Value::List * list = std::get_if<Value::List>(&value.data))
    {
        if (list->empty())
            return "none";
        if (list->size() > MAX_NUMBERS && std::ranges::all_of(*list, [](const Value & item) {
            return std::holds_alternative<int64_t>(item.data); }))
            return std::format("{} numbers, see --json", list->size());
    }
    return std::nullopt;
}

void write(std::string & text, const Value & value, const std::string & indent)
{
    if (const auto line = onOneLine(value))
        text += indent + *line + "\n";
    else if (const Value::Object * object = std::get_if<Value::Object>(&value.data))
    {
        for (const auto & [name, field] : *object)
        {
            const auto line = onOneLine(field);
            text += std::format("{}{}:{}\n", indent, name, line ? " " + *line : "");
            if (!line)
                write(text, field, indent + "  ");
        }
    }
    else if (const Value::List * list = std::get_if<Value::List>(&value.data))
        for (const Value & item : *list)
        {
            const size_t start = text.size();
            write(text, item, indent + "  ");
            text[start + indent.size()] = '-';
        }
}
}

std::string toLines(const Value & value)
{
    std::string text;
    write(text, value, "");
    return text;
}
}
