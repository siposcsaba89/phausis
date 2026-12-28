#include <logic/memory_relief.h>

namespace desktop
{
namespace
{
constexpr uint64_t MB = uint64_t(1) << 20;
}

MemoryRelief reliefFor(uint64_t spare, bool is_warned)
{
    if (is_warned || spare < 128 * MB)
        return MemoryRelief::OtherPhotos;
    if (spare < 256 * MB)
        return MemoryRelief::KeptDetail;
    if (spare < 384 * MB)
        return MemoryRelief::KeptPictures;
    return spare < 512 * MB ? MemoryRelief::Prepared : MemoryRelief::None;
}
}
