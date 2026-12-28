#pragma once

#include <cstdint>
#include <gpu/device.h>

namespace desktop::gpu
{
/// Of the memory that belongs to the graphics chip, in bytes.
struct MemoryState
{
    uint64_t free = 0; /// what this program can still get without pushing out others
    uint64_t used = 0; /// by this program, 0 when it is not known
};

MemoryState memoryOf(const DeviceInfo & device);
}
