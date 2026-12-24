#pragma once

#include <model/image_writer.h>
#include "file_writer.h"

namespace rawio
{
/// Compresses and writes one strip of rows after another, so the file is never complete in memory.
void writeTiff(NewFile & file, const model::Image & image, const model::TiffOptions & options);
}
