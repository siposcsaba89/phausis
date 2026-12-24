#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <model/image.h>

namespace desktop
{
/// The colours of a screen as x and y of CIE 1931.
struct Primaries
{
    model::Point red;
    model::Point green;
    model::Point blue;
    model::Point white;

    bool operator==(const Primaries &) const = default;
};

inline constexpr Primaries SRGB{{0.64f, 0.33f}, {0.30f, 0.60f}, {0.15f, 0.06f}, {0.3127f, 0.3290f}};
inline constexpr Primaries DISPLAY_P3{{0.68f, 0.32f}, {0.265f, 0.69f}, {0.15f, 0.06f}, {0.3127f, 0.3290f}};

/// What the system knows about the screen of a window. Without any of it the screen counts as sRGB.
struct ScreenColours
{
    std::string id; /// the same one for this screen every time, or empty
    /// The system converts what the window draws, so the window must not.
    bool is_managed = false;
    std::vector<uint8_t> profile; /// ICC
    std::string profile_name;
    std::optional<Primaries> primaries; /// the screen's own data, not checked

    bool operator==(const ScreenColours &) const = default;
};

/// From linear sRGB to the linear colours of the screen, row by row. Each row adds up to 1, so greys keep their numbers.
using ScreenMatrix = std::array<float, 9>;

enum class ScreenChoice
{
    Automatic,
    Standard, /// never converts
    Wide /// the screen's own data without a look at the profile, or else Display P3
};

std::string_view nameOf(ScreenChoice choice);
std::optional<ScreenChoice> findScreenChoice(std::string_view name);

/// Where the conversion comes from.
enum class ScreenSource
{
    Standard, /// nothing to convert
    Managed,
    Profile,
    OwnData,
    Assumed
};

struct ScreenConversion
{
    ScreenSource source = ScreenSource::Standard;
    std::optional<ScreenMatrix> matrix; /// empty when the colours stay as they are
};

/// Empty when there is nothing to convert.
std::optional<ScreenMatrix> matrixFor(const Primaries & screen);
ScreenConversion chooseConversion(const ScreenColours & screen, ScreenChoice choice);
}
