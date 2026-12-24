#pragma once

#include <atomic>
#include <optional>
#include <vector>
#include <color/profile_store.h>
#include <model/look_fit.h>
#include "core/file_system.h"
#include "core/looks.h"

namespace core
{
/// Blocks.
model::Result<std::vector<model::PhotoId>> findLookPhotos(FileSystem & disk, const LookPhotos & wanted, const std::atomic<bool> & stop);

/// Null when there are no such photos.
const model::LookGroup * chooseGroup(const model::LookSurvey & survey, const LookWish & wish);
}
