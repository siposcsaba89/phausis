#pragma once
#include <inttypes.h>
#include <cassert>

namespace rp
{
template<typename From, typename To>
inline constexpr To convertToInterval(const From min_t, const From max_t,
    const From val,
    const To min_x, const To max_x)
{
    //assert(val >= min_t && val <= max_t && min_t < max_t);
    return To((val - min_t) / float(max_t - min_t) * (max_x - min_x) + min_x);
}

}