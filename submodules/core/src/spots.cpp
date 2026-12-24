#include "core/spots.h"

#include <algorithm>
#include <format>
#include <string>
#include <utility>
#include <vector>
#include "core/document.h"
#include "core/edit_rules.h"
#include "core/param_list.h"

namespace core
{
namespace
{
using model::ParamId;
using Found = model::Result<model::Spots>;

std::unexpected<model::Error> error(model::ErrorCode code, std::string message)
{
    return std::unexpected(model::Error{code, std::move(message)});
}

bool isShare(float value)
{
    return value >= 0.0f && value <= 1.0f;
}

model::Result<void> checkPoint(model::Point point)
{
    if (!isShare(point.x) || !isShare(point.y))
        return error(model::ErrorCode::InvalidValue, "a position must be from 0 to 1 of the image");
    return {};
}

model::Point onSensor(const Document & document, model::Point point)
{
    const Eigen::Vector2f place = document.geometry().imageToSensor({point.x, point.y});
    return {std::clamp(place.x(), 0.0f, 1.0f), std::clamp(place.y(), 0.0f, 1.0f)};
}

model::Result<void> checkImage(const Document & document, std::optional<uint64_t> revision)
{
    if (document.isReadOnly())
        return error(model::ErrorCode::ReadOnly, "the edits of this photo can only be viewed");
    if (revision && !document.isSameImage(*revision))
        return error(model::ErrorCode::StaleRevision, "the image has changed, render it again");
    return {};
}

model::Result<void> checkIndex(const Document & document, std::optional<uint64_t> revision, size_t index)
{
    if (const auto checked = checkImage(document, revision); !checked)
        return checked;
    if (revision && !document.hasSameSpots(*revision))
        return error(model::ErrorCode::StaleRevision, "the spots have changed, list them again");
    if (index >= document.state()->spots.size())
        return error(model::ErrorCode::NotFound, std::format("there is no spot {}", index));
    return {};
}

void finish(Command & command, model::Spots spots, Operation operation, Origin origin)
{
    Document & document = command.document();
    const auto result = document.apply({{{ParamId::spots, std::move(spots)}}}, operation, origin.actor, origin.group);
    if (result)
        command.finish(CommandResult{*result == CommitResult::Added, document.revision()});
    else
        command.finish(std::unexpected(result.error()));
}

void findAndFinish(Workspace & workspace, Command & command, model::Spots spots, size_t index, Operation operation, Origin origin)
{
    if (const auto checked = checkSpots(spots); !checked)
        return command.finish(std::unexpected(checked.error()));
    if (spots[index].own_source)
        return finish(command, std::move(spots), operation, origin);
    workspace.renderer().chooseSources(command.document().photo(), std::move(spots), {index}, model::Priority::VisiblePreview,
        command.continueWith<Found>([operation, origin](Command & command, Found found) {
            if (!found)
                return command.finish(std::unexpected(found.error()));
            finish(command, std::move(*found), operation, origin);
        }));
}

float inside(float centre, float margin)
{
    return margin >= 0.5f ? 0.5f : std::clamp(centre, margin, 1.0f - margin);
}
}

model::Spot withSource(model::Spot spot, model::Point source, model::Size photo)
{
    const float height = spot.radius * float(photo.width) / float(photo.height);
    spot.source = {inside(source.x, spot.radius), inside(source.y, height)};
    return spot;
}

model::Spot movedSpot(model::Spot spot, model::Point centre, model::Size photo)
{
    const model::Point source{spot.source.x + centre.x - spot.centre.x, spot.source.y + centre.y - spot.centre.y};
    spot.centre = {std::clamp(centre.x, 0.0f, 1.0f), std::clamp(centre.y, 0.0f, 1.0f)};
    return withSource(spot, source, photo);
}

void addSpot(Workspace & workspace, model::PhotoId photo, std::optional<uint64_t> revision, model::Point centre, float radius,
    std::optional<model::Point> source, Origin origin, CommandDone done)
{
    workspace.submit({std::move(photo)}, [=, &workspace](Command & command) {
        const Document & document = command.document();
        auto checked = checkImage(document, revision).and_then([&] { return checkPoint(centre); });
        if (checked && source)
            checked = checkPoint(*source);
        if (!checked)
            return command.finish(std::unexpected(checked.error()));
        const model::Point place = onSensor(document, centre);
        model::Spot spot{place, radius, place, source.has_value()};
        if (source)
            spot = withSource(spot, onSensor(document, *source), document.sensorSize());
        model::Spots spots = document.state()->spots;
        spots.push_back(spot);
        const size_t index = spots.size() - 1;
        findAndFinish(workspace, command, std::move(spots), index, Operation::AddSpot, origin);
    }, std::move(done));
}

void changeSpot(Workspace & workspace, model::PhotoId photo, std::optional<uint64_t> revision, size_t index, SpotChange change, Origin origin,
    CommandDone done)
{
    workspace.submit({std::move(photo)}, [=, &workspace](Command & command) {
        const Document & document = command.document();
        auto checked = checkIndex(document, revision, index);
        for (const std::optional<model::Point> & point : {change.centre, change.source})
            if (checked && point)
                checked = checkPoint(*point);
        if (!checked)
            return command.finish(std::unexpected(checked.error()));
        if (change.source && change.finds_source)
            return command.finish(error(model::ErrorCode::InvalidValue, "a source cannot be given and found at the same time"));
        model::Spots spots = document.state()->spots;
        model::Spot & spot = spots[index];
        const model::Size size = document.sensorSize();
        if (change.centre)
            spot = movedSpot(spot, onSensor(document, *change.centre), size);
        if (change.radius)
        {
            spot.radius = *change.radius;
            if (const auto usable = checkSpots(spots); !usable)
                return command.finish(std::unexpected(usable.error()));
            spot = withSource(spot, spot.source, size);
        }
        if (change.source)
        {
            spot = withSource(spot, onSensor(document, *change.source), size);
            spot.own_source = true;
        }
        if (change.finds_source)
            spot.own_source = false;
        findAndFinish(workspace, command, std::move(spots), index, Operation::ChangeSpot, origin);
    }, std::move(done));
}

void removeSpot(Workspace & workspace, model::PhotoId photo, std::optional<uint64_t> revision, size_t index, Origin origin, CommandDone done)
{
    workspace.submit({std::move(photo)}, [=](Command & command) {
        const Document & document = command.document();
        if (const auto checked = checkIndex(document, revision, index); !checked)
            return command.finish(std::unexpected(checked.error()));
        model::Spots spots = document.state()->spots;
        spots.erase(spots.begin() + ptrdiff_t(index));
        finish(command, std::move(spots), Operation::RemoveSpot, origin);
    }, std::move(done));
}

void commitSpot(Workspace & workspace, std::shared_ptr<EditSession> session, size_t index, CommandDone done)
{
    std::vector<model::PhotoId> photos;
    if (session && session->isOpen())
        photos.push_back(session->photo());
    workspace.submit(std::move(photos), [session, index, &workspace](Command & command) {
        const auto commit = [session](Command & command) {
            if (!session || !session->isOpen())
                return command.finish(error(model::ErrorCode::Cancelled, "the edit session has ended"));
            const auto result = session->commit();
            if (!result)
                return command.finish(std::unexpected(result.error()));
            command.finish(CommandResult{*result == CommitResult::Added, command.document().revision()});
        };
        if (!session || !session->isOpen())
            return commit(command);
        const Document & document = command.document();
        const model::Spots & changed = session->preview()->spots;
        model::Spots spots = document.state()->spots; // another change can have ended since the session began
        if (document.isReadOnly() || index >= spots.size() || changed.size() != spots.size())
            return commit(command);
        spots[index] = changed[index];
        if (const auto set = session->set(ParamId::spots, spots); !set || spots[index].own_source || spots == document.state()->spots)
            return commit(command);
        workspace.renderer().chooseSources(document.photo(), spots, {index}, model::Priority::VisiblePreview,
            command.continueWith<Found>([session, commit](Command & command, Found found) {
                if (found && session->isOpen())
                    (void)session->set(ParamId::spots, std::move(*found));
                commit(command);
            }));
    }, std::move(done));
}
}
