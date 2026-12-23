#include "core/value.h"

#include <algorithm>
#include <utility>
#include "text.h"

namespace core
{
Value::Value() = default;
Value::Value(double value) : data(value) {}
Value::Value(float value) : data(shortDouble(value)) {}
Value::Value(const char * value) : data(std::string(value)) {}
Value::Value(std::string_view value) : data(std::string(value)) {}
Value::Value(std::string value) : data(std::move(value)) {}
Value::Value(Bytes value) : data(std::move(value)) {}
Value::Value(List value) : data(std::move(value)) {}
Value::Value(Object value) : data(std::move(value)) {}

const Value * Value::find(std::string_view name) const
{
    const Object * object = std::get_if<Object>(&data);
    return object ? core::find(*object, name) : nullptr;
}

bool Value::operator==(const Value & other) const
{
    return data == other.data;
}

const Value * find(const Value::Object & object, std::string_view name)
{
    const auto it = std::ranges::find(object, name, &Value::Field::name);
    return it == object.end() ? nullptr : &it->value;
}
}
