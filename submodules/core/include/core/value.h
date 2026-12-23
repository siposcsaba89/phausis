#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace core
{
/// Arguments and results of the command list. It holds the same kinds of values as JSON and also binary data, but depends
/// on no library.
struct Value
{
    struct Field;
    using Bytes = std::vector<std::byte>;
    using List = std::vector<Value>;
    using Object = std::vector<Field>;

    std::variant<std::monostate, bool, int64_t, double, std::string, Bytes, List, Object> data;

    Value();
    template <std::integral T>
    Value(T value);
    Value(double value);
    /// Becomes the double with the fewest digits that converts back to the same float.
    Value(float value);
    Value(const char * value);
    Value(std::string_view value);
    Value(std::string value);
    Value(Bytes value);
    Value(List value);
    Value(Object value);

    /// The field of an object, null when there is none.
    const Value * find(std::string_view name) const;

    bool operator==(const Value & other) const;
};

struct Value::Field
{
    std::string name;
    Value value;

    bool operator==(const Field &) const = default;
};

template <std::integral T>
Value::Value(T value)
{
    if constexpr (std::same_as<T, bool>)
        data = value;
    else
        data = static_cast<int64_t>(value);
}

const Value * find(const Value::Object & object, std::string_view name);
}
