#pragma once

#include <model/image.h>
#include "gpu/device.h"
#include "gpu/memory.h"

namespace desktop::gpu
{
/// A whole photo with smaller levels, so that any part of it can be shown in any size without another copy. The chip must
/// have finished with it before it ends.
class PhotoTexture
{
public:
    /// Longer sides do not fit on this chip.
    static int32_t largestSide(const Device & device);

    /// Copies pixels with three colours of 8 bits and waits for the chip, so it belongs on a worker. Throws Failure.
    PhotoTexture(Device & device, const model::Image & photo);

    VkImageView view() const;
    model::Size size() const;
private:
    model::Size m_size;
    Image m_image;
};
}
