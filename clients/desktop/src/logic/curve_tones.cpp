#include "logic/curve_tones.h"

#include <algorithm>
#include <iterator>
#include <utility>

namespace desktop
{
namespace
{
using Background = std::pair<std::string_view, CurveBackground>;

constexpr Background BACKGROUNDS[] = {
    {"off", CurveBackground::Off},
    {"before", CurveBackground::Before},
    {"before_after", CurveBackground::BeforeAndAfter},
};

}

std::string_view nameOf(CurveBackground background)
{
    return std::ranges::find(BACKGROUNDS, background, &Background::second)->first;
}

std::optional<CurveBackground> findCurveBackground(std::string_view name)
{
    const auto found = std::ranges::find(BACKGROUNDS, name, &Background::first);
    return found == std::end(BACKGROUNDS) ? std::nullopt : std::optional(found->second);
}

bool showsBefore(CurveBackground background)
{
    return background != CurveBackground::Off;
}

bool showsAfter(CurveBackground background)
{
    return background == CurveBackground::BeforeAndAfter;
}

std::shared_ptr<const model::EditState> withoutCurve(const model::EditState & state)
{
    auto result = std::make_shared<model::EditState>(state);
    result->tone.curve = {};
    return result;
}

model::RenderStatistics countCurveInputs(const model::Image & picture)
{
    model::RenderStatistics result;
    if (picture.format != model::OutputFormat::Rgb8)
        return result;
    for (size_t i = 0; i + 2 < picture.pixels.size(); i += 3)
        for (size_t channel = 0; channel < 3; ++channel)
            ++result.histogram[channel][size_t(picture.pixels[i + channel])];
    return result;
}
}
