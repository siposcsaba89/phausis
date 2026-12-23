#pragma once

#include <string_view>
#include <model/edit.h>
#include <model/error.h>
#include "core/photo_profiles.h"

namespace core
{
inline constexpr std::string_view AS_SHOT = "as_shot";
inline constexpr std::string_view CUSTOM = "custom";

/// Returns the value in the type of the parameter.
model::Result<model::ParamValue> checkValue(model::ParamId id, const model::ParamValue & value,
    const PhotoProfiles & profiles);

/// Returns the points sorted by x.
model::Result<color::ToneCurve> checkCurve(color::ToneCurve curve);

model::Result<model::EditPatch> checkPatch(const model::EditPatch & patch, const PhotoProfiles & profiles);

/// Adds a checked value. "As shot" removes temperature and tint, and the reverse.
void setValue(model::EditPatch & patch, model::ParamId id, model::ParamValue value);

/// The patch must be checked.
model::EditState applyPatch(model::EditState state, const model::EditPatch & patch, const PhotoProfiles & profiles);
}
