#pragma once

#include <span>
#include "gpu/device.h"

namespace desktop::gpu
{
/// Writes the graphics chips and their limits into the log. Null when none can be used.
void noteDevices(std::span<const DeviceInfo> devices, const DeviceInfo * chosen);
}
