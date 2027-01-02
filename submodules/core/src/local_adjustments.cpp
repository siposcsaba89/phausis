#include <core/local_adjustments.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>
#include <string>
#include <utility>
#include <vector>
#include <core/document.h>
#include <core/edit_rules.h>
#include <core/param_list.h>

namespace core
{
namespace
{
using model::LinearShape;
using model::LocalAdjustment;
using model::LocalAdjustments;
using model::ParamId;
using model::RadialShape;

std::unexpected<model::Error> error(model::ErrorCode code, std::string message)
{
    return std::unexpected(model::Error{code, std::move(message)});
}

/// From shares of one picture to shares of another one that is only moved, turned or mirrored against it.
struct Conversion
{
    Eigen::Affine2d pixels;
    Eigen::Vector2d from_size;
    Eigen::Vector2d to_size;

    void convert(model::Point & point) const
    {
        const Eigen::Vector2d place = (pixels * Eigen::Vector2d(point.x, point.y).cwiseProduct(from_size)).cwiseQuotient(to_size);
        point = {float(place.x()), float(place.y())};
    }
    void convertAngle(float & angle) const
    {
        const double radians = angle * std::numbers::pi / 180.0;
        const Eigen::Vector2d direction = pixels.linear() * Eigen::Vector2d(std::cos(radians), std::sin(radians));
        angle = float(std::remainder(std::atan2(direction.y(), direction.x()) * 180.0 / std::numbers::pi, 180.0));
    }
    LocalAdjustment operator()(LocalAdjustment adjustment) const
    {
        if (auto * linear = std::get_if<LinearShape>(&adjustment.shape))
        {
            convert(linear->start);
            convert(linear->end);
        }
        else
        {
            auto & radial = std::get<RadialShape>(adjustment.shape);
            convert(radial.centre);
            convertAngle(radial.angle);
        }
        return adjustment;
    }
};

Conversion toSensor(const color::Geometry & geometry)
{
    return {geometry.imagePixelsToSensor(), geometry.imageSize().cast<double>(), geometry.sensor_size.cast<double>()};
}

Conversion toImage(const color::Geometry & geometry)
{
    const Conversion back = toSensor(geometry);
    return {back.pixels.inverse(), back.to_size, back.from_size};
}

model::Result<void> checkImage(const Document & document, std::optional<uint64_t> revision)
{
    if (const auto editable = document.checkEditable(); !editable)
        return editable;
    if (revision && !document.isSameImage(*revision))
        return error(model::ErrorCode::StaleRevision, "the image has changed, render it again");
    return {};
}

model::Result<void> checkIndex(const Document & document, std::optional<uint64_t> revision, size_t index)
{
    if (const auto checked = checkImage(document, revision); !checked)
        return checked;
    if (revision && !document.hasSameLocalAdjustments(*revision))
        return error(model::ErrorCode::StaleRevision, "the gradients have changed, list them again");
    if (index >= document.state()->local_adjustments.size())
        return error(model::ErrorCode::NotFound, std::format("there is no gradient {}", index));
    return {};
}

void finish(Command & command, LocalAdjustments adjustments, Operation operation, Origin origin)
{
    Document & document = command.document();
    const auto result = document.apply({{{ParamId::local_adjustments, std::move(adjustments)}}}, operation, origin.actor, origin.group);
    if (result)
        command.finish(CommandResult{*result == CommitResult::Added, document.revision()});
    else
        command.finish(std::unexpected(result.error()));
}

template <typename T>
void setIfGiven(T & value, const std::optional<T> & given)
{
    if (given)
        value = *given;
}

model::Result<void> changeShape(LinearShape & shape, const LocalAdjustmentChange & change, const Conversion & to_sensor)
{
    if (change.centre || change.radius_x || change.radius_y || change.angle || change.feather || change.outside)
        return error(model::ErrorCode::InvalidValue, "a linear gradient has only a start and an end");
    for (const auto & [point, given] : {std::pair(&shape.start, &change.start), std::pair(&shape.end, &change.end)})
        if (*given)
        {
            *point = **given;
            to_sensor.convert(*point);
        }
    return {};
}

model::Result<void> changeShape(RadialShape & shape, const LocalAdjustmentChange & change, const Conversion & to_sensor)
{
    if (change.start || change.end)
        return error(model::ErrorCode::InvalidValue, "a radial gradient has no start and no end");
    if (change.centre)
    {
        shape.centre = *change.centre;
        to_sensor.convert(shape.centre);
    }
    if (change.angle)
    {
        shape.angle = *change.angle;
        to_sensor.convertAngle(shape.angle);
    }
    setIfGiven(shape.radius_x, change.radius_x);
    setIfGiven(shape.radius_y, change.radius_y);
    setIfGiven(shape.feather, change.feather);
    setIfGiven(shape.outside, change.outside);
    return {};
}

void keepInRange(model::Point & point)
{
    point = {std::clamp(point.x, LocalAdjustment::MIN_POSITION, LocalAdjustment::MAX_POSITION),
        std::clamp(point.y, LocalAdjustment::MIN_POSITION, LocalAdjustment::MAX_POSITION)};
}
}

LocalAdjustment onImage(LocalAdjustment adjustment, const color::Geometry & geometry)
{
    return toImage(geometry)(std::move(adjustment));
}

LocalAdjustment onSensor(LocalAdjustment adjustment, const color::Geometry & geometry)
{
    return toSensor(geometry)(std::move(adjustment));
}

LocalAdjustments movedToPhoto(LocalAdjustments adjustments, const color::Geometry & from, const color::Geometry & to)
{
    if (from.orientation == to.orientation && from.framing.turn == to.framing.turn)
        return adjustments;
    const auto whole = [](const color::Geometry & geometry) {
        return color::Geometry{geometry.sensor_size, geometry.orientation, {.turn = geometry.framing.turn}};
    };
    for (LocalAdjustment & adjustment : adjustments)
    {
        adjustment = onSensor(onImage(std::move(adjustment), whole(from)), whole(to));
        if (auto * linear = std::get_if<LinearShape>(&adjustment.shape))
        {
            keepInRange(linear->start);
            keepInRange(linear->end);
        }
        else
            keepInRange(std::get<RadialShape>(adjustment.shape).centre);
    }
    return adjustments;
}

void addLocalAdjustment(Workspace & workspace, model::PhotoId photo, std::optional<uint64_t> revision, LocalAdjustment adjustment,
    Origin origin, CommandDone done)
{
    workspace.submit({std::move(photo)}, [=](Command & command) {
        const Document & document = command.document();
        if (const auto checked = checkImage(document, revision); !checked)
            return command.finish(std::unexpected(checked.error()));
        LocalAdjustments adjustments = document.state()->local_adjustments;
        adjustments.push_back(onSensor(adjustment, document.geometry()));
        finish(command, std::move(adjustments), Operation::AddLocalAdjustment, origin);
    }, std::move(done));
}

void changeLocalAdjustment(Workspace & workspace, model::PhotoId photo, std::optional<uint64_t> revision, size_t index,
    LocalAdjustmentChange change, Origin origin, CommandDone done)
{
    workspace.submit({std::move(photo)}, [=](Command & command) {
        const Document & document = command.document();
        if (const auto checked = checkIndex(document, revision, index); !checked)
            return command.finish(std::unexpected(checked.error()));
        LocalAdjustments adjustments = document.state()->local_adjustments;
        LocalAdjustment & adjustment = adjustments[index];
        const Conversion to_sensor = toSensor(document.geometry());
        const auto changed = std::visit([&](auto & shape) { return changeShape(shape, change, to_sensor); }, adjustment.shape);
        if (!changed)
            return command.finish(std::unexpected(changed.error()));
        for (const LocalSetting & setting : localSettings())
            if (const auto given = change.settings.find(setting.param); given != change.settings.end())
                adjustment.settings.*setting.field = given->second;
        finish(command, std::move(adjustments), Operation::ChangeLocalAdjustment, origin);
    }, std::move(done));
}

void removeLocalAdjustment(Workspace & workspace, model::PhotoId photo, std::optional<uint64_t> revision, size_t index, Origin origin,
    CommandDone done)
{
    workspace.submit({std::move(photo)}, [=](Command & command) {
        const Document & document = command.document();
        if (const auto checked = checkIndex(document, revision, index); !checked)
            return command.finish(std::unexpected(checked.error()));
        LocalAdjustments adjustments = document.state()->local_adjustments;
        adjustments.erase(adjustments.begin() + ptrdiff_t(index));
        finish(command, std::move(adjustments), Operation::RemoveLocalAdjustment, origin);
    }, std::move(done));
}

void commitLocalAdjustment(Workspace & workspace, std::shared_ptr<EditSession> session, size_t index, CommandDone done)
{
    std::vector<model::PhotoId> photos;
    if (session && session->isOpen())
        photos.push_back(session->photo());
    workspace.submit(std::move(photos), [session, index](Command & command) {
        if (!session || !session->isOpen())
            return command.finish(error(model::ErrorCode::Cancelled, "the edit session has ended"));
        const LocalAdjustments changed = session->preview()->local_adjustments;
        LocalAdjustments adjustments = command.document().state()->local_adjustments;
        if (index >= changed.size() || changed.size() > adjustments.size())
        {
            session->cancel();
            return command.finish(error(model::ErrorCode::Cancelled, "the gradient was removed meanwhile"));
        }
        adjustments[index] = changed[index];
        (void)session->set(ParamId::local_adjustments, std::move(adjustments));
        const auto result = session->commit();
        if (!result)
            return command.finish(std::unexpected(result.error()));
        command.finish(CommandResult{*result == CommitResult::Added, command.document().revision()});
    }, std::move(done));
}
}
