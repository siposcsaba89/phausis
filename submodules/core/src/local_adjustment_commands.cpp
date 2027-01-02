#include <local_adjustment_commands.h>

#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <arguments.h>
#include <command_support.h>
#include <core/document.h>
#include <core/local_adjustments.h>
#include <core/param_list.h>
#include <text.h>

namespace core
{
namespace
{
Value describeLocalAdjustments(const Document & document)
{
    const color::Geometry geometry = document.geometry();
    Value::List adjustments;
    for (const model::LocalAdjustment & adjustment : document.state()->local_adjustments)
    {
        Value::Object described{{"index", adjustments.size()}};
        for (auto & field : toValue(onImage(adjustment, geometry)))
            described.push_back(std::move(field));
        adjustments.push_back(std::move(described));
    }
    return Value::Object{{"revision", document.revision()}, {"local_adjustments", std::move(adjustments)}};
}

ArgumentInfo revisionArgument(std::string description)
{
    return {"revision", std::move(description) + ". The command fails when the photo has changed since then. Without it the "
        "current state is used.", ArgumentType::Integer, false, 0.0};
}

std::optional<uint64_t> revisionOf(const Arguments & arguments)
{
    return arguments.has("revision") ? std::optional(static_cast<uint64_t>(arguments.integer("revision"))) : std::nullopt;
}

ArgumentInfo indexArgument()
{
    return {"index", "The number of the gradient from list_local_adjustments", ArgumentType::Integer, true, 0.0,
        double(model::LocalAdjustment::MAX_COUNT)};
}

ArgumentInfo number(const char * name, const char * description, bool required)
{
    return {name, description, ArgumentType::Number, required};
}

ArgumentInfo radius(const char * name, const char * description, bool required)
{
    return {name, description, ArgumentType::Number, required, shortDouble(model::LocalAdjustment::MIN_RADIUS),
        shortDouble(model::LocalAdjustment::MAX_RADIUS)};
}

std::vector<ArgumentInfo> linearArguments(bool required)
{
    return {number("start_x", "Where the full effect ends. 0 is the left edge of the upright image, 1 the right one, and it can be outside", required),
        number("start_y", "Together with start_x, 0 is the top edge, 1 the bottom one", required),
        number("end_x", "From here on there is no effect", required), number("end_y", "Together with end_x", required)};
}

std::vector<ArgumentInfo> radialArguments(bool required)
{
    return {number("x", "Centre, 0 is the left edge of the upright image, 1 the right one, and it can be outside", required),
        number("y", "Together with x, 0 is the top edge, 1 the bottom one", required),
        radius("radius_x", "Share of the width of the whole photo without a crop, before it is turned upright", required),
        radius("radius_y", "The same for the other direction. Equal numbers are a circle", required),
        {"angle", "Degrees by which the ellipse is turned clockwise on the upright image", ArgumentType::Number, false, -180.0, 180.0},
        {"feather", "Share of the radius that is transition, 0 is a hard edge. 0.5 for a new one", ArgumentType::Number, false, 0.0, 1.0},
        {"outside", "true works outside of the ellipse instead of inside", ArgumentType::Boolean, false}};
}

std::vector<ArgumentInfo> settingArguments()
{
    std::vector<ArgumentInfo> result;
    for (const LocalSetting & setting : localSettings())
    {
        const ParamInfo & info = *findParam(setting.param);
        result.push_back({std::string(info.name), std::format("{}, added to the one of the whole photo", info.label), ArgumentType::Number,
            false, setting.range.min, setting.range.max});
    }
    return result;
}

std::vector<ArgumentInfo> joined(std::initializer_list<std::vector<ArgumentInfo>> parts)
{
    std::vector<ArgumentInfo> result;
    for (const std::vector<ArgumentInfo> & part : parts)
        result.insert(result.end(), part.begin(), part.end());
    return result;
}

/// Both numbers or none.
model::Result<std::optional<model::Point>> optionalPoint(const Arguments & arguments, const char * x, const char * y)
{
    if (arguments.has(x) != arguments.has(y))
        return std::unexpected(model::Error{model::ErrorCode::InvalidValue, std::format("{} and {} are only possible together", x, y)});
    return arguments.has(x) ? std::optional(model::Point{arguments.number(x), arguments.number(y)}) : std::nullopt;
}

std::optional<float> optionalNumber(const Arguments & arguments, std::string_view name)
{
    return arguments.has(name) ? std::optional(arguments.number(name)) : std::nullopt;
}

std::optional<bool> optionalSwitch(const Arguments & arguments, std::string_view name)
{
    return arguments.has(name) ? std::optional(arguments.boolean(name)) : std::nullopt;
}

model::LocalSettings settingsOf(const Arguments & arguments)
{
    model::LocalSettings settings;
    for (const LocalSetting & setting : localSettings())
        settings.*setting.field = optionalNumber(arguments, findParam(setting.param)->name).value_or(0.0f);
    return settings;
}

void addLinear(Workspace & workspace, const Value::Object & values, Origin origin, CallDone done)
{
    const Arguments arguments(values);
    addLocalAdjustment(workspace, arguments.photo("photo"), revisionOf(arguments),
        {model::LinearShape{{arguments.number("start_x"), arguments.number("start_y")}, {arguments.number("end_x"), arguments.number("end_y")}},
            settingsOf(arguments)}, origin, withChange(std::move(done)));
}

void addRadial(Workspace & workspace, const Value::Object & values, Origin origin, CallDone done)
{
    const Arguments arguments(values);
    model::RadialShape shape{{arguments.number("x"), arguments.number("y")}, arguments.number("radius_x"), arguments.number("radius_y")};
    shape.angle = optionalNumber(arguments, "angle").value_or(shape.angle);
    shape.feather = optionalNumber(arguments, "feather").value_or(shape.feather);
    shape.outside = optionalSwitch(arguments, "outside").value_or(shape.outside);
    addLocalAdjustment(workspace, arguments.photo("photo"), revisionOf(arguments), {shape, settingsOf(arguments)}, origin,
        withChange(std::move(done)));
}

void change(Workspace & workspace, const Value::Object & values, Origin origin, CallDone done)
{
    const Arguments arguments(values);
    const auto start = optionalPoint(arguments, "start_x", "start_y"), end = optionalPoint(arguments, "end_x", "end_y"),
        centre = optionalPoint(arguments, "x", "y");
    for (const auto * point : {&start, &end, &centre})
        if (!*point)
            return done ? done(std::unexpected(point->error())) : void();
    LocalAdjustmentChange change{*start, *end, *centre, optionalNumber(arguments, "radius_x"), optionalNumber(arguments, "radius_y"),
        optionalNumber(arguments, "angle"), optionalNumber(arguments, "feather"), optionalSwitch(arguments, "outside")};
    for (const LocalSetting & setting : localSettings())
        if (const auto value = optionalNumber(arguments, findParam(setting.param)->name))
            change.settings.emplace(setting.param, *value);
    changeLocalAdjustment(workspace, arguments.photo("photo"), revisionOf(arguments), static_cast<size_t>(arguments.integer("index")),
        std::move(change), origin, withChange(std::move(done)));
}

void list(Workspace & workspace, const Value::Object & values, Origin, CallDone done)
{
    answerWithPhoto(workspace, Arguments(values).photo("photo"), describeLocalAdjustments, std::move(done));
}
}

std::vector<CommandInfo> localAdjustmentCommands()
{
    const ArgumentInfo image_revision = revisionArgument("The revision of the image the place was chosen on");
    const ArgumentInfo list_revision = revisionArgument("The revision from list_local_adjustments");
    return {
        {"list_local_adjustments", "The gradients of a photo, which change the light and the saturation of a part of it. Positions are 0 to 1 "
            "of the upright image, and outside of it when the crop hides them. The revision is for change_local_adjustment and "
            "remove_local_adjustment.", {onePhoto()}, list, true},
        {"add_linear_gradient", "Changes one side of the photo, such as a sky that is too bright. The effect is full before the start and "
            "fades out until the end. It becomes the last one of list_local_adjustments.",
            joined({{onePhoto()}, linearArguments(true), settingArguments(), {image_revision}}), addLinear},
        {"add_radial_gradient", "Changes an ellipse of the photo or everything around it, such as a face in the shade. It becomes the last "
            "one of list_local_adjustments.",
            joined({{onePhoto()}, radialArguments(true), settingArguments(), {image_revision}}), addRadial},
        {"change_local_adjustment", "Moves a gradient or changes its settings. What is not given stays. start and end are only for a linear "
            "one, the centre, the radii, angle, feather and outside only for a radial one.",
            joined({{onePhoto(), indexArgument()}, linearArguments(false), radialArguments(false), settingArguments(), {list_revision}}), change},
        {"remove_local_adjustment", "Removes one gradient. reset_params with the setting local_adjustments removes all.",
            {onePhoto(), indexArgument(), list_revision},
            [](Workspace & workspace, const Value::Object & values, Origin origin, CallDone done) {
                const Arguments arguments(values);
                removeLocalAdjustment(workspace, arguments.photo("photo"), revisionOf(arguments),
                    static_cast<size_t>(arguments.integer("index")), origin, withChange(std::move(done)));
            }},
    };
}
}
