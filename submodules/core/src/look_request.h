#pragma once

#include <atomic>
#include <cstddef>
#include <memory>
#include <model/look_fit.h>
#include "core/looks.h"

namespace core
{
struct LookSources
{
    std::shared_ptr<model::PhotoSource> source;
    std::shared_ptr<FileSystem> disk;
    std::shared_ptr<model::LookLibrary> looks;
};

struct ChosenPhotos
{
    size_t found = 0;
    model::LookRequest request;
};

/// Finds the photos and chooses those to learn from. Blocks. The only place that decides about photos.
model::Result<ChosenPhotos> chooseLookPhotos(const LookSources & sources, const LookPhotos & wanted, const std::atomic<bool> & stop);
}
