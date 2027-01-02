#pragma once

#include <set>
#include <model/edit.h>
#include <model/error.h>
#include "core/param_list.h"
#include "core/photo_profiles.h"

namespace core
{
/// Returns the value in the type of the parameter.
model::Result<model::ParamValue> checkValue(model::ParamId id, const model::ParamValue & value,
    const PhotoProfiles & profiles);

/// Returns the points sorted by x.
model::Result<color::ToneCurve> checkCurve(color::ToneCurve curve);

model::Result<color::Crop> checkCrop(const color::Crop & crop);
model::Result<void> checkSpots(const model::Spots & spots);
model::Result<void> checkLocalAdjustments(const model::LocalAdjustments & adjustments);

/// A setting can always be set to the value it has in the current state, also outside its limits.
model::Result<model::EditPatch> checkPatch(const model::EditPatch & patch, const PhotoProfiles & profiles,
    const model::EditState * current = nullptr);

/// Adds a checked value. "As shot" removes temperature and tint, and the reverse.
void setValue(model::EditPatch & patch, model::ParamId id, model::ParamValue value);

/// The patch must be checked.
model::EditState applyPatch(model::EditState state, const model::EditPatch & patch, const PhotoProfiles & profiles);

/// The stored value, or the calculated one for temperature and tint as shot. The setting must be in the list.
model::ParamValue currentValue(const model::EditState & state, model::ParamId id, const PhotoProfiles & profiles);

/// Leads back to the defaults. Temperature or tint alone keeps the other one.
model::EditPatch resetPatch(const std::set<model::ParamId> & settings, const model::EditState & state,
    const PhotoProfiles & profiles);
}
