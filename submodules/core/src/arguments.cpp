#include "arguments.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <format>
#include <limits>
#include <optional>
#include <ranges>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>
#include "text.h"

namespace core
{
namespace
{
const size_t MAX_NAME_IN_MESSAGE = 50;
const std::array LINEAR_FIELDS{"start_x", "start_y", "end_x", "end_y"};
const std::array RADIAL_FIELDS{"x", "y", "radius_x", "radius_y", "angle", "feather"};
const double LARGEST_WHOLE_NUMBER = 9007199254740992.0; // from here on a double skips whole numbers

std::unexpected<model::Error> invalid(std::string message)
{
    return std::unexpected(model::Error{model::ErrorCode::InvalidValue, std::move(message)});
}

std::string join(const auto & names)
{
    std::string result;
    for (const std::string_view name : names)
        result += (result.empty() ? "" : ", ") + std::string(name);
    return result.empty() ? "none" : result;
}

std::optional<double> toNumber(const Value & value)
{
    if (const int64_t * whole = std::get_if<int64_t>(&value.data))
        return static_cast<double>(*whole);
    if (const double * number = std::get_if<double>(&value.data))
        return *number;
    return std::nullopt;
}

/// A number beyond the range of float becomes infinite, which every rule rejects.
float toFloat(double value)
{
    if (std::abs(value) > std::numeric_limits<float>::max())
        return std::copysign(std::numeric_limits<float>::infinity(), static_cast<float>(std::copysign(1.0, value)));
    return static_cast<float>(value);
}

bool isWhole(const Value & value)
{
    if (std::holds_alternative<int64_t>(value.data))
        return true;
    const double * number = std::get_if<double>(&value.data);
    return number && std::abs(*number) < LARGEST_WHOLE_NUMBER && *number == std::floor(*number);
}

std::filesystem::path toPath(const std::string & text)
{
    return std::filesystem::path(std::u8string(text.begin(), text.end())).lexically_normal();
}

model::Result<void> checkNumber(const ArgumentInfo & expected, const Value & value, const std::string & name)
{
    const std::optional<double> number = toNumber(value);
    if (!number)
        return invalid(name + " must be a number");
    if (expected.type == ArgumentType::Integer && !isWhole(value))
        return invalid(name + " must be a whole number");
    if (expected.param)
        return {};
    if (!std::isfinite(*number))
        return invalid(name + " must be a finite number");
    if (expected.min && *number < *expected.min)
        return invalid(std::format("{} must be at least {}", name, *expected.min));
    if (expected.max && *number > *expected.max)
        return invalid(std::format("{} must be at most {}", name, *expected.max));
    return {};
}

model::Result<void> checkText(const ArgumentInfo & expected, const Value & value, const std::string & name)
{
    const std::string * text = std::get_if<std::string>(&value.data);
    if (!text)
        return invalid(name + " must be a text");
    if (!isUtf8(*text))
        return invalid(name + " is not valid UTF-8");
    if (!expected.param && !expected.allowed.empty() && !std::ranges::contains(expected.allowed, *text))
        return invalid(std::format("{} must be one of: {}", name, join(expected.allowed)));
    if (expected.type == ArgumentType::Text || (expected.type == ArgumentType::Source && isCameraSource(*text)))
        return {};
    if (std::ranges::any_of(*text, [](unsigned char c) { return c < 0x20; }))
        return invalid(name + " must not contain control characters");
    const std::filesystem::path path = toPath(*text);
    if (expected.type == ArgumentType::Folder && !path.is_absolute())
        return invalid(name + " must be the full path of a folder");
    if (expected.type == ArgumentType::Source && !path.is_absolute())
        return invalid(name + " must be camera, camera:NAME or the full path of a folder");
    if (expected.type == ArgumentType::Photo && (!path.is_absolute() || !path.has_filename()))
        return invalid(name + " must be the full path of a photo");
    return {};
}

model::Result<void> checkObject(const std::vector<ArgumentInfo> & expected, const Value::Object & object,
    const std::string & prefix);

model::Result<void> check(const ArgumentInfo & expected, const Value & value, const std::string & name)
{
    switch (expected.type)
    {
    case ArgumentType::Integer:
    case ArgumentType::Number: return checkNumber(expected, value, name);
    case ArgumentType::Boolean:
        return std::holds_alternative<bool>(value.data) ? model::Result<void>() : invalid(name + " must be true or false");
    case ArgumentType::Text:
    case ArgumentType::Photo:
    case ArgumentType::Source:
    case ArgumentType::Folder: return checkText(expected, value, name);
    case ArgumentType::List:
    {
        const Value::List * list = std::get_if<Value::List>(&value.data);
        if (!list)
            return invalid(name + " must be a list");
        if (list->size() < expected.min_items)
            return invalid(std::format("{} needs at least {} item", name, expected.min_items));
        if (expected.max_items > 0 && list->size() > expected.max_items)
            return invalid(std::format("{} can have at most {} items", name, expected.max_items));
        for (size_t i = 0; i < list->size(); ++i)
            if (auto checked = check(expected.content.front(), (*list)[i], std::format("{}[{}]", name, i)); !checked)
                return checked;
        return {};
    }
    case ArgumentType::Object:
    {
        const Value::Object * object = std::get_if<Value::Object>(&value.data);
        return object ? checkObject(expected.content, *object, name + ".") : invalid(name + " must be an object");
    }
    }
    std::unreachable();
}

model::Result<void> checkObject(const std::vector<ArgumentInfo> & expected, const Value::Object & object,
    const std::string & prefix)
{
    std::set<std::string_view> given;
    for (const auto & [name, value] : object)
    {
        const auto info = std::ranges::find(expected, name, &ArgumentInfo::name);
        if (info == expected.end())
            return invalid(std::format("unknown argument {}{}, possible: {}", prefix,
                safeText(name, MAX_NAME_IN_MESSAGE), join(expected | std::views::transform(&ArgumentInfo::name))));
        if (!given.insert(name).second)
            return invalid(std::format("{}{} is given twice", prefix, name));
        if (auto checked = check(*info, value, prefix + name); !checked)
            return checked;
    }
    for (const ArgumentInfo & info : expected)
        if (info.required && !given.contains(info.name))
            return invalid(std::format("{}{} is missing", prefix, info.name));
    return {};
}

color::ToneCurve toCurve(const Value & value)
{
    color::ToneCurve curve;
    for (const Value & point : std::get<Value::List>(value.data))
        curve.points.emplace_back(toFloat(*toNumber(*point.find("x"))), toFloat(*toNumber(*point.find("y"))));
    return curve;
}

color::Crop toCrop(const Value & value)
{
    const auto side = [&](const char * name) { return toFloat(*toNumber(*value.find(name))); };
    return {side("x"), side("y"), side("width"), side("height")};
}

model::Spots toSpots(const Value & value)
{
    model::Spots spots;
    for (const Value & spot : std::get<Value::List>(value.data))
    {
        const auto number = [&](const char * name) { return toFloat(*toNumber(*spot.find(name))); };
        spots.push_back({{number("x"), number("y")}, number("radius"), {number("source_x"), number("source_y")},
            std::get<bool>(spot.find("own_source")->data)});
    }
    return spots;
}

ArgumentInfo spotArgument()
{
    ArgumentInfo spot{"", "", ArgumentType::Object};
    for (const char * name : {"x", "y", "radius", "source_x", "source_y"})
        spot.content.push_back({name, "", ArgumentType::Number, true, 0.0, 1.0});
    spot.content[2].description = "Share of the width";
    spot.content.push_back({"own_source", "Whether the user chose the source", ArgumentType::Boolean});
    return spot;
}

/// A field that is missing or belongs to the other shape becomes a number that the rules reject.
model::LocalAdjustments toLocalAdjustments(const Value & value)
{
    model::LocalAdjustments adjustments;
    for (const Value & item : std::get<Value::List>(value.data))
    {
        const bool is_linear = std::get<std::string>(item.find("shape")->data) == "linear";
        const auto has_any = [&](const auto & names) { return std::ranges::any_of(names, [&](const char * name) { return item.find(name); }); };
        const bool is_mixed = is_linear ? has_any(RADIAL_FIELDS) || item.find("outside") : has_any(LINEAR_FIELDS);
        const auto number = [&](std::string_view name) {
            const Value * found = item.find(name);
            return found && !is_mixed ? toFloat(*toNumber(*found)) : std::numeric_limits<float>::quiet_NaN();
        };
        model::LocalAdjustment adjustment;
        if (is_linear)
            adjustment.shape = model::LinearShape{{number("start_x"), number("start_y")}, {number("end_x"), number("end_y")}};
        else
        {
            const Value * outside = item.find("outside");
            adjustment.shape = model::RadialShape{{number("x"), number("y")}, number("radius_x"), number("radius_y"), number("angle"),
                number("feather"), outside && std::get<bool>(outside->data)};
        }
        for (const LocalSetting & setting : localSettings())
            if (const Value * found = item.find(findParam(setting.param)->name))
                adjustment.settings.*setting.field = toFloat(*toNumber(*found));
        adjustments.push_back(std::move(adjustment));
    }
    return adjustments;
}

ArgumentInfo localAdjustmentArgument()
{
    ArgumentInfo adjustment{"", "", ArgumentType::Object};
    ArgumentInfo shape{"shape", "linear needs start_x, start_y, end_x and end_y, radial needs x, y, radius_x, radius_y, angle and feather"};
    shape.allowed = {"linear", "radial"};
    adjustment.content.push_back(std::move(shape));
    for (const auto & names : {std::span<const char * const>(LINEAR_FIELDS), std::span<const char * const>(RADIAL_FIELDS)})
        for (const char * name : names)
            adjustment.content.push_back({name, "", ArgumentType::Number, false});
    adjustment.content.push_back({"outside", "true works outside of the ellipse", ArgumentType::Boolean, false});
    for (const LocalSetting & setting : localSettings())
        adjustment.content.push_back({std::string(findParam(setting.param)->name), "", ArgumentType::Number, false, setting.range.min,
            setting.range.max});
    return adjustment;
}

model::ParamValue toParamValue(ParamType type, const Value & value)
{
    switch (type)
    {
    case ParamType::Number: return toFloat(*toNumber(value));
    case ParamType::Name:
    case ParamType::Profile: return std::get<std::string>(value.data);
    case ParamType::Curve: return toCurve(value);
    case ParamType::Crop: return toCrop(value);
    case ParamType::Switch: return std::get<bool>(value.data);
    case ParamType::Spots: return toSpots(value);
    case ParamType::LocalAdjustments: return toLocalAdjustments(value);
    }
    std::unreachable();
}

ArgumentInfo valueArgument(const ParamInfo & info)
{
    std::string description(info.label);
    if (!info.unit.empty())
        description += std::format(" in {}", info.unit);
    ArgumentInfo result{std::string(info.name), description};
    switch (info.type)
    {
    case ParamType::Number:
    {
        const NumberRange & range = std::get<NumberRange>(info.limits);
        result.type = ArgumentType::Number;
        result.min = range.min;
        result.max = range.max;
        break;
    }
    case ParamType::Name: result.allowed = std::get<std::vector<std::string_view>>(info.limits); break;
    case ParamType::Profile: result.description += " as name@version, see list_profiles"; break;
    case ParamType::Switch: result.type = ArgumentType::Boolean; break;
    case ParamType::Curve: result = curveArgument(result.name, result.description); break;
    case ParamType::Spots:
        result.type = ArgumentType::List;
        result.content = {spotArgument()};
        break;
    case ParamType::LocalAdjustments:
        result.type = ArgumentType::List;
        result.content = {localAdjustmentArgument()};
        break;
    case ParamType::Crop:
        result.type = ArgumentType::Object;
        for (const char * corner : {"x", "y"})
            result.content.push_back({corner, "", ArgumentType::Number, true, -0.5, 1.0});
        for (const char * side : {"width", "height"})
            result.content.push_back({side, "", ArgumentType::Number, true, 0.0, 1.0});
        break;
    }
    if (!info.description.empty())
        result.description += std::format(": {}", info.description);
    result.required = false;
    result.param = info.id;
    return result;
}
}

model::Result<void> checkArguments(const std::vector<ArgumentInfo> & expected, const Value::Object & arguments)
{
    return checkObject(expected, arguments, "");
}

Arguments::Arguments(const Value::Object & values) :
    m_values(values)
{
}

bool Arguments::has(std::string_view name) const
{
    return find(m_values, name) != nullptr;
}

Arguments Arguments::object(std::string_view name) const
{
    return Arguments(std::get<Value::Object>(at(name).data));
}

bool Arguments::boolean(std::string_view name) const
{
    return std::get<bool>(at(name).data);
}

model::PhotoId Arguments::photo(std::string_view name) const
{
    return {toPath(text(name))};
}

std::vector<model::PhotoId> Arguments::photos(std::string_view name) const
{
    std::vector<model::PhotoId> result;
    for (const Value & photo : std::get<Value::List>(at(name).data))
        result.push_back({toPath(std::get<std::string>(photo.data))});
    return result;
}

std::filesystem::path Arguments::folder(std::string_view name) const
{
    const std::filesystem::path path = toPath(text(name));
    return path.has_filename() || !path.has_relative_path() ? path : path.parent_path();
}

const std::string & Arguments::text(std::string_view name) const
{
    return std::get<std::string>(at(name).data);
}

int64_t Arguments::integer(std::string_view name) const
{
    const Value & value = at(name);
    const int64_t * whole = std::get_if<int64_t>(&value.data);
    return whole ? *whole : static_cast<int64_t>(std::get<double>(value.data));
}

float Arguments::number(std::string_view name) const
{
    return toFloat(*toNumber(at(name)));
}

color::ToneCurve Arguments::curve(std::string_view name) const
{
    return toCurve(at(name));
}

std::set<model::ParamId> Arguments::settings(std::string_view name) const
{
    std::set<model::ParamId> result;
    for (const Value & setting : std::get<Value::List>(at(name).data))
        result.insert(findParam(std::get<std::string>(setting.data))->id);
    return result;
}

model::EditPatch Arguments::patch(std::string_view name) const
{
    model::EditPatch result;
    for (const auto & [setting, value] : std::get<Value::Object>(at(name).data))
    {
        const ParamInfo & info = *findParam(setting);
        result.values.emplace(info.id, toParamValue(info.type, value));
    }
    return result;
}

const Value & Arguments::at(std::string_view name) const
{
    return *find(m_values, name);
}

ArgumentInfo photoArgument(std::string name, std::string description)
{
    return {std::move(name), std::move(description), ArgumentType::Photo};
}

ArgumentInfo photosArgument(std::string name, std::string description)
{
    ArgumentInfo result{std::move(name), std::move(description), ArgumentType::List};
    result.min_items = 1;
    result.content = {photoArgument("", "")};
    return result;
}

ArgumentInfo settingsArgument(std::string name, std::string description)
{
    ArgumentInfo setting;
    for (const ParamInfo & info : paramList())
        setting.allowed.push_back(info.name);
    ArgumentInfo result{std::move(name), std::move(description), ArgumentType::List};
    result.min_items = 1;
    result.content = {std::move(setting)};
    return result;
}

ArgumentInfo curveArgument(std::string name, std::string description)
{
    ArgumentInfo point{"", "", ArgumentType::Object};
    for (const char * axis : {"x", "y"})
        point.content.push_back({axis, "", ArgumentType::Number, true, 0.0, 1.0});
    ArgumentInfo result{std::move(name), std::move(description), ArgumentType::List};
    result.description += ": points with different x, at least two, or none for a straight line";
    result.content = {std::move(point)};
    return result;
}

ArgumentInfo patchArgument(std::string name, std::string description)
{
    ArgumentInfo result{std::move(name), std::move(description), ArgumentType::Object};
    for (const ParamInfo & info : paramList())
        result.content.push_back(valueArgument(info));
    return result;
}

Value::Object toValue(const model::LocalAdjustment & adjustment)
{
    Value::Object result;
    if (const auto * linear = std::get_if<model::LinearShape>(&adjustment.shape))
        result = {{"shape", "linear"}, {"start_x", linear->start.x}, {"start_y", linear->start.y}, {"end_x", linear->end.x},
            {"end_y", linear->end.y}};
    else
    {
        const auto & radial = std::get<model::RadialShape>(adjustment.shape);
        result = {{"shape", "radial"}, {"x", radial.centre.x}, {"y", radial.centre.y}, {"radius_x", radial.radius_x},
            {"radius_y", radial.radius_y}, {"angle", radial.angle}, {"feather", radial.feather}, {"outside", radial.outside}};
    }
    for (const LocalSetting & setting : localSettings())
        result.push_back({std::string(findParam(setting.param)->name), adjustment.settings.*setting.field});
    return result;
}

Value toValue(const model::ParamValue & value)
{
    return std::visit([]<typename T>(const T & v) -> Value {
        if constexpr (std::is_same_v<T, color::ToneCurve>)
        {
            Value::List points;
            for (const Eigen::Vector2f & point : v.points)
                points.push_back(Value::Object{{"x", point.x()}, {"y", point.y()}});
            return points;
        }
        else if constexpr (std::is_same_v<T, color::Crop>)
            return Value::Object{{"x", v.x}, {"y", v.y}, {"width", v.width}, {"height", v.height}};
        else if constexpr (std::is_same_v<T, model::Spots>)
        {
            Value::List spots;
            for (const model::Spot & spot : v)
                spots.push_back(Value::Object{{"x", spot.centre.x}, {"y", spot.centre.y}, {"radius", spot.radius},
                    {"source_x", spot.source.x}, {"source_y", spot.source.y}, {"own_source", spot.own_source}});
            return spots;
        }
        else if constexpr (std::is_same_v<T, model::LocalAdjustments>)
        {
            Value::List adjustments;
            for (const model::LocalAdjustment & adjustment : v)
                adjustments.push_back(toValue(adjustment));
            return adjustments;
        }
        else
            return v;
    }, value);
}
}
