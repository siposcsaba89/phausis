#pragma once

#include <cstdint>
#include <model/photo.h>
#include <model/render.h>

namespace core
{
/// A part of a JPEG, upright and in sRGB, with 8 bits per colour. It blocks and is never enlarged.
model::Result<model::RenderResult> readJpegPart(model::PhotoSource & source, const model::PhotoId & photo,
    const model::PhotoInfo & info, const model::Rect & region, int32_t longest_side);
}
