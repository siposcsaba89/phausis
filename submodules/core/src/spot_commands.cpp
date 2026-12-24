#include "spot_commands.h"

#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include "arguments.h"
#include "core/document.h"
#include "core/spots.h"
#include "import_commands.h"
#include "text.h"

namespace core
{
namespace
{
Value describeSpots(const Document & document)
{
    const color::Geometry geometry = document.geometry();
    Value::List spots;
    for (const model::Spot & spot : document.state()->spots)
    {
        const Eigen::Vector2f centre = geometry.sensorToImage({spot.centre.x, spot.centre.y});
        const Eigen::Vector2f source = geometry.sensorToImage({spot.source.x, spot.source.y});
        spots.push_back(Value::Object{{"index", spots.size()}, {"x", centre.x()}, {"y", centre.y()}, {"radius", spot.radius},
            {"source_x", source.x()}, {"source_y", source.y()}, {"own_source", spot.own_source}});
    }
    return Value::Object{{"revision", document.revision()}, {"spots", std::move(spots)}};
}

ArgumentInfo spotRevision(std::string description)
{
    return {"revision", std::move(description) + ". The command fails when the photo has changed since then. Without it the "
        "current state is used.", ArgumentType::Integer, false, 0.0};
}

std::optional<uint64_t> revisionOf(const Arguments & arguments)
{
    return arguments.has("revision") ? std::optional(static_cast<uint64_t>(arguments.integer("revision"))) : std::nullopt;
}

ArgumentInfo spotIndex()
{
    return {"index", "The number of the spot from list_spots", ArgumentType::Integer, true, 0.0, double(model::Spot::MAX_COUNT)};
}

ArgumentInfo place(const char * name, const char * description, bool required)
{
    return {name, description, ArgumentType::Number, required, 0.0, 1.0};
}

ArgumentInfo spotRadius(bool required)
{
    return {"radius", "Share of the width of the whole photo without a crop, before it is turned upright", ArgumentType::Number,
        required, shortDouble(model::Spot::MIN_RADIUS), shortDouble(model::Spot::MAX_RADIUS)};
}

/// Both numbers or none.
model::Result<std::optional<model::Point>> optionalPlace(const Arguments & arguments, const char * x, const char * y)
{
    if (arguments.has(x) != arguments.has(y))
        return std::unexpected(model::Error{model::ErrorCode::InvalidValue, std::format("{} and {} are only possible together", x, y)});
    return arguments.has(x) ? std::optional(model::Point{arguments.number(x), arguments.number(y)}) : std::nullopt;
}

void addSpotHandler(Workspace & workspace, const Value::Object & values, Origin origin, CallDone done)
{
    const Arguments arguments(values);
    const auto source = optionalPlace(arguments, "source_x", "source_y");
    if (!source)
        return done ? done(std::unexpected(source.error())) : void();
    addSpot(workspace, arguments.photo("photo"), revisionOf(arguments),
        {arguments.number("x"), arguments.number("y")}, arguments.number("radius"), *source, origin, withChange(std::move(done)));
}

void changeSpotHandler(Workspace & workspace, const Value::Object & values, Origin origin, CallDone done)
{
    const Arguments arguments(values);
    const auto centre = optionalPlace(arguments, "x", "y"), source = optionalPlace(arguments, "source_x", "source_y");
    if (!centre || !source)
        return done ? done(std::unexpected((centre ? source : centre).error())) : void();
    SpotChange change{.centre = *centre, .source = *source};
    if (arguments.has("radius"))
        change.radius = arguments.number("radius");
    change.finds_source = arguments.has("find_source") && arguments.boolean("find_source");
    changeSpot(workspace, arguments.photo("photo"), revisionOf(arguments),
        static_cast<size_t>(arguments.integer("index")), change, origin, withChange(std::move(done)));
}

void listSpots(Workspace & workspace, const Value::Object & values, Origin, CallDone done)
{
    answerWithPhoto(workspace, Arguments(values).photo("photo"), describeSpots, std::move(done));
}

ArgumentInfo onePhoto()
{
    return photoArgument("photo", "Full path of the photo");
}
}

std::vector<CommandInfo> spotCommands()
{
    return {
        {"list_spots", "The places of a photo that are repaired, such as dust on the sensor. Positions are 0 to 1 of the upright "
            "image, and outside of it when the crop hides them. The revision is for change_spot and remove_spot.", {onePhoto()},
            listSpots, true},
        {"add_spot", "Repairs a round place, such as dust on the sensor or a small blemish, with another area of the photo. It "
            "becomes the last one of list_spots.",
            {onePhoto(),
             place("x", "Centre, 0 is the left edge of the upright image, 1 the right one", true),
             place("y", "Centre, 0 is the top edge of the upright image, 1 the bottom one", true), spotRadius(true),
             place("source_x", "Centre of the area it is repaired with, in the upright image. Without it the program finds the best "
                "one nearby.", false),
             place("source_y", "Together with source_x", false),
             spotRevision("The revision of the image the place was chosen on")}, addSpotHandler},
        {"change_spot", "Moves a spot, changes its size or the area it is repaired with. When a spot has a source that the program "
            "found, it finds a new one.",
            {onePhoto(), spotIndex(), place("x", "New centre in the upright image", false),
             place("y", "Together with x", false), spotRadius(false),
             place("source_x", "New centre of the source in the upright image", false),
             place("source_y", "Together with source_x", false),
             {"find_source", "true lets the program find the source again when it was given", ArgumentType::Boolean, false},
             spotRevision("The revision from list_spots")}, changeSpotHandler},
        {"remove_spot", "Shows one spot as it was. reset_params with the setting spots removes all.",
            {onePhoto(), spotIndex(), spotRevision("The revision from list_spots")},
            [](Workspace & workspace, const Value::Object & values, Origin origin, CallDone done) {
                const Arguments arguments(values);
                removeSpot(workspace, arguments.photo("photo"), revisionOf(arguments),
                    static_cast<size_t>(arguments.integer("index")), origin, withChange(std::move(done)));
            }},
    };
}
}
