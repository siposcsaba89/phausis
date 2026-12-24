#pragma once

#include <algorithm>
#include <cmath>
#include <color/profile.h>

namespace model
{
/// How far blacks moves the black point of the DNG method. Fine near 0, and the ends reach the whole range.
inline double blackPointChange(double blacks)
{
    const double share = blacks / 100.0;
    return blacks * (0.3 + 0.7 * share * share) * (blacks > 0.0 ? 1.05 : 0.95);
}

/// For color::ColorParameters::shadows.
inline float blackPointOf(float blacks)
{
    return float(double(color::ColorParameters().shadows) - blackPointChange(blacks));
}

/// Edits from before the setting blacks have the black point itself, under the name shadows.
inline float blacksFromOldShadows(float shadows)
{
    const double change = double(color::ColorParameters().shadows) - shadows;
    if (change == 0.0)
        return 0.0f;
    double low = -100.0, high = 100.0;
    for (int i = 0; i < 60; ++i)
    {
        const double middle = 0.5 * (low + high);
        (blackPointChange(middle) < change ? low : high) = middle;
    }
    return float(0.5 * (low + high));
}
}
