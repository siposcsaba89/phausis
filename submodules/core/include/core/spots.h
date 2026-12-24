#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <model/edit.h>
#include <model/image.h>
#include <model/photo.h>
#include "core/edit_session.h"
#include "core/workspace.h"

namespace core
{
/// Positions are on the upright image of a revision, or on the current one without a revision. A radius is a share of the width of the sensor.
struct SpotChange
{
    std::optional<model::Point> centre = {};
    std::optional<float> radius = {};
    std::optional<model::Point> source = {}; /// its centre. Without it the program finds one, unless the user chose the source before
    bool finds_source = false; /// forgets the one that the user chose
};

/// Both keep the area inside the photo, whose size is that of the active area of the sensor. The source moves along.
model::Spot movedSpot(model::Spot spot, model::Point centre, model::Size photo);
model::Spot withSource(model::Spot spot, model::Point source, model::Size photo);

/// The new spot is the last one. Without a source the program finds one.
void addSpot(Workspace & workspace, model::PhotoId photo, std::optional<uint64_t> revision, model::Point centre, float radius,
    std::optional<model::Point> source, Origin origin, CommandDone done);
void changeSpot(Workspace & workspace, model::PhotoId photo, std::optional<uint64_t> revision, size_t index, SpotChange change, Origin origin,
    CommandDone done);
void removeSpot(Workspace & workspace, model::PhotoId photo, std::optional<uint64_t> revision, size_t index, Origin origin, CommandDone done);
/// As commit(), but finds the source of this spot first when it is not one that the user chose.
void commitSpot(Workspace & workspace, std::shared_ptr<EditSession> session, size_t index, CommandDone done);
}
