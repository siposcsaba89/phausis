#include "common/json_value.h"

#include <cstdint>
#include <limits>
#include <string>
#include <type_traits>
#include <utility>

namespace common
{
namespace
{
const int MAX_DEPTH = 16;

model::Result<core::Value> convert(const Json & json, int depth)
{
    if (depth > MAX_DEPTH)
        return std::unexpected(model::Error{model::ErrorCode::InvalidValue, "the arguments are nested too deeply"});
    if (json.is_object())
    {
        core::Value::Object object;
        for (const auto & [name, item] : json.items())
        {
            auto value = convert(item, depth + 1);
            if (!value)
                return value;
            object.push_back({name, std::move(*value)});
        }
        return object;
    }
    if (json.is_array())
    {
        core::Value::List list;
        for (const Json & item : json)
        {
            auto value = convert(item, depth + 1);
            if (!value)
                return value;
            list.push_back(std::move(*value));
        }
        return list;
    }
    if (json.is_string())
        return json.get<std::string>();
    if (json.is_boolean())
        return json.get<bool>();
    if (json.is_number_unsigned() && json.get<uint64_t>() > uint64_t(std::numeric_limits<int64_t>::max()))
        return json.get<double>();
    if (json.is_number_integer())
        return json.get<int64_t>();
    if (json.is_number())
        return json.get<double>();
    return core::Value();
}
}

Json toJson(const core::Value & value)
{
    return std::visit([]<typename T>(const T & data) -> Json {
        if constexpr (std::is_same_v<T, std::monostate> || std::is_same_v<T, core::Value::Bytes>)
            return nullptr;
        else if constexpr (std::is_same_v<T, core::Value::List>)
        {
            Json list = Json::array();
            for (const core::Value & item : data)
                list.push_back(toJson(item));
            return list;
        }
        else if constexpr (std::is_same_v<T, core::Value::Object>)
        {
            Json object = Json::object();
            for (const auto & [name, item] : data)
                object[name] = toJson(item);
            return object;
        }
        else
            return data;
    }, value.data);
}

model::Result<core::Value> fromJson(const Json & json)
{
    return convert(json, 0);
}

std::string toText(const Json & json)
{
    return json.dump(-1, ' ', false, Json::error_handler_t::replace);
}
}
