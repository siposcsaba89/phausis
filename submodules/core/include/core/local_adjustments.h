#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <color/geometry.h>
#include <model/edit.h>
#include <model/photo.h>
#include <core/edit_session.h>
#include <core/workspace.h>

namespace core
{
/// Only what is given changes. Positions and the angle are on the upright image, radii are shares of the width of the sensor.
struct LocalAdjustmentChange
{
    std::optional<model::Point> start = {}; /// these two only of a linear gradient, the next ones only of a radial one
    std::optional<model::Point> end = {};
    std::optional<model::Point> centre = {};
    std::optional<float> radius_x = {};
    std::optional<float> radius_y = {};
    std::optional<float> angle = {};
    std::optional<float> feather = {};
    std::optional<bool> outside = {};
    std::map<model::ParamId, float> settings = {}; /// those of localSettings()
};

/// Between the sensor and the upright, cropped image of this geometry. Its distortion does not count.
model::LocalAdjustment onImage(model::LocalAdjustment adjustment, const color::Geometry & geometry);
model::LocalAdjustment onSensor(model::LocalAdjustment adjustment, const color::Geometry & geometry);

/// For another photo: what was at the top of the upright picture without a crop is at the top again.
model::LocalAdjustments movedToPhoto(model::LocalAdjustments adjustments, const color::Geometry & from, const color::Geometry & to);

/// The shape is on the upright image of the revision, or on the current one without a revision. The new one is the last.
void addLocalAdjustment(Workspace & workspace, model::PhotoId photo, std::optional<uint64_t> revision, model::LocalAdjustment adjustment,
    Origin origin, CommandDone done);
void changeLocalAdjustment(Workspace & workspace, model::PhotoId photo, std::optional<uint64_t> revision, size_t index,
    LocalAdjustmentChange change, Origin origin, CommandDone done);
void removeLocalAdjustment(Workspace & workspace, model::PhotoId photo, std::optional<uint64_t> revision, size_t index, Origin origin,
    CommandDone done);
/// As commit(), but changes only this one in the list that the photo has then.
void commitLocalAdjustment(Workspace & workspace, std::shared_ptr<EditSession> session, size_t index, CommandDone done);
}
