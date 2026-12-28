#pragma once

#include <model/file_writer.h>
#include <model/image_writer.h>

namespace rawio
{
/// Compresses and writes one strip of rows after another, so the file is never complete in memory.
void writeTiff(model::FileWriter & file, const model::Image & image, const model::TiffOptions & options);
}
