#pragma once

#include <optional>
#include <model/look_fit.h>
#include <model/photo.h>

namespace lookfit
{
/// Why no look can be learned from this photo, as far as its data tell.
std::optional<model::SkipReason> checkPhoto(const model::PhotoInfo & info);
}
