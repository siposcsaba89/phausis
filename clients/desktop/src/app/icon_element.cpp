#include "app/icon_element.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <utility>
#include <vector>
#include <RmlUi/Core/ComputedValues.h>
#include <RmlUi/Core/Mesh.h>
#include <RmlUi/Core/PropertyIdSet.h>
#include <RmlUi/Core/RenderManager.h>
#include "app/shapes.h"

namespace desktop
{
namespace
{
using Points = std::vector<Rml::Vector2f>;

struct Line
{
    Points points;
    bool closed = false;
    std::optional<Rml::Vector2f> centre = {}; /// of a filled shape, which sees all its points
};

struct Drawing
{
    std::string_view name;
    float grid; /// the positions are 0 to this number
    float width;
    std::vector<Line> lines;
};

/// Angles in degrees, clockwise from the right.
Points arc(Rml::Vector2f centre, float radius, float from, float to)
{
    constexpr int STEPS = 24;
    Points points;
    for (int i = 0; i <= STEPS; ++i)
    {
        const float angle = (from + (to - from) * float(i) / STEPS) * std::numbers::pi_v<float> / 180.0f;
        points.push_back(centre + Rml::Vector2f(std::cos(angle), std::sin(angle)) * radius);
    }
    return points;
}

Points gearPoints(Rml::Vector2f centre, float outer, float inner)
{
    constexpr int TEETH = 8;
    constexpr std::pair<float, bool> CORNERS[] = {{-14.0f, false}, {-9.0f, true}, {9.0f, true}, {14.0f, false}};
    Points points;
    for (int tooth = 0; tooth < TEETH; ++tooth)
        for (const auto & [offset, is_outer] : CORNERS)
        {
            const float angle = (360.0f / TEETH * float(tooth) + offset) * std::numbers::pi_v<float> / 180.0f;
            points.push_back(centre + Rml::Vector2f(std::cos(angle), std::sin(angle)) * (is_outer ? outer : inner));
        }
    return points;
}

Points joined(std::initializer_list<Points> parts)
{
    Points result;
    for (const Points & part : parts)
        result.insert(result.end(), part.begin(), part.end());
    return result;
}

const std::vector<Drawing> & drawings()
{
    static const std::vector<Drawing> all{
        {"logo_stem", 16.0f, 2.5f, {{{{3.6f, 15.0f}, {3.6f, 5.6f}}}}},
        {"logo_bowl", 16.0f, 2.5f, {{joined({{{3.6f, 7.4f}}, arc({8.2f, 5.6f}, 4.6f, 180, 465)})}}},
        {"logo_light", 16.0f, 1.0f, {{arc({7.0f, 10.0f}, 1.4f, 0, 345), true, {{7.0f, 10.0f}}}}},
        {"open", 16.0f, 1.3f, {{{{2, 13}, {2, 3.5f}, {6.2f, 3.5f}, {7.8f, 5.3f}, {14, 5.3f}, {14, 13}}, true}}},
        {"blocked", 16.0f, 1.3f,
            {{{{2, 13}, {2, 3.5f}, {6.2f, 3.5f}, {7.8f, 5.3f}, {14, 5.3f}, {14, 13}}, true},
             {{{6.3f, 7.4f}, {9.7f, 10.8f}}}, {{{9.7f, 7.4f}, {6.3f, 10.8f}}}}},
        {"drive", 16.0f, 1.3f,
            {{{{1.8f, 9}, {4, 3.8f}, {12, 3.8f}, {14.2f, 9}, {14.2f, 12.6f}, {1.8f, 12.6f}}, true},
             {{{1.8f, 9}, {14.2f, 9}}}, {{{10.6f, 10.8f}, {12, 10.8f}}}}},
        {"folders", 16.0f, 1.3f,
            {{{{2, 3}, {14, 3}, {14, 13}, {2, 13}}, true}, {{{6.4f, 3}, {6.4f, 13}}}}},
        {"new_folder", 16.0f, 1.3f,
            {{{{2, 13}, {2, 3.5f}, {6.2f, 3.5f}, {7.8f, 5.3f}, {14, 5.3f}, {14, 13}}, true},
             {{{8, 7}, {8, 11.4f}}}, {{{5.8f, 9.2f}, {10.2f, 9.2f}}}}},
        {"collapse", 16.0f, 1.3f,
            {{{{4.6f, 2.6f}, {8, 6}, {11.4f, 2.6f}}}, {{{4.6f, 13.4f}, {8, 10}, {11.4f, 13.4f}}}}},
        {"star", 16.0f, 1.3f, {{starPoints({8, 8.5f}, 6.2f, 2.7f), true}}},
        {"full_star", 16.0f, 1.3f, {{starPoints({8, 8.5f}, 6.2f, 2.7f), true, {{8, 8.5f}}}}},
        {"flag", 16.0f, 1.3f,
            {{{{3.6f, 14.2f}, {3.6f, 2.4f}}}, {{{3.6f, 2.8f}, {12.8f, 2.8f}, {10.6f, 5.9f}, {12.8f, 9}, {3.6f, 9}}, false, {{6, 5.9f}}}}},
        {"no_flag", 16.0f, 1.3f,
            {{{{3.6f, 14.2f}, {3.6f, 2.4f}}}, {{{3.6f, 2.8f}, {12.8f, 2.8f}, {10.6f, 5.9f}, {12.8f, 9}, {3.6f, 9}}}}},
        {"reject", 16.0f, 1.3f,
            {{{{3.6f, 14.2f}, {3.6f, 2.4f}}}, {{{3.6f, 2.8f}, {12.8f, 2.8f}, {10.6f, 5.9f}, {12.8f, 9}, {3.6f, 9}}},
             {{{8.6f, 10.6f}, {13, 15}}}, {{{13, 10.6f}, {8.6f, 15}}}}},
        {"undo", 16.0f, 1.3f,
            {{joined({{{2.8f, 6.3f}}, arc({9.8f, 9.3f}, 3, -90, 90), {{6, 12.3f}}})},
             {{{5.8f, 3.3f}, {2.8f, 6.3f}, {5.8f, 9.3f}}}}},
        {"redo", 16.0f, 1.3f,
            {{joined({{{13.2f, 6.3f}}, arc({6.2f, 9.3f}, 3, 270, 90), {{10, 12.3f}}})},
             {{{10.2f, 3.3f}, {13.2f, 6.3f}, {10.2f, 9.3f}}}}},
        {"history", 16.0f, 1.3f, {{arc({8, 8}, 5.8f, 0, 345), true}, {{{8, 4.6f}, {8, 8}, {10.6f, 9.6f}}}}},
        {"reset", 16.0f, 1.3f, {{arc({8, 8.4f}, 5, -145, 150)}, {{{3.6f, 2.4f}, {3.9f, 5.6f}, {7.1f, 5.4f}}}}},
        {"photo", 16.0f, 0.8f,
            {{{{1.5f, 3}, {14.5f, 3}, {14.5f, 13}, {1.5f, 13}}, true},
             {{{1.5f, 11.2f}, {5.6f, 7.2f}, {8.4f, 9.9f}, {10.4f, 8.2f}, {14.5f, 11.8f}}},
             {arc({10.8f, 5.7f}, 1, 0, 345), true}}},
        {"gallery", 16.0f, 1.3f,
            {{{{2.5f, 2.5f}, {6.7f, 2.5f}, {6.7f, 6.7f}, {2.5f, 6.7f}}, true},
             {{{9.3f, 2.5f}, {13.5f, 2.5f}, {13.5f, 6.7f}, {9.3f, 6.7f}}, true},
             {{{2.5f, 9.3f}, {6.7f, 9.3f}, {6.7f, 13.5f}, {2.5f, 13.5f}}, true},
             {{{9.3f, 9.3f}, {13.5f, 9.3f}, {13.5f, 13.5f}, {9.3f, 13.5f}}, true}}},
        {"edit", 16.0f, 1.3f,
            {{{{2.5f, 13.5f}, {3.2f, 10.2f}, {10.9f, 2.5f}, {13.5f, 5.1f}, {5.8f, 12.8f}}, true},
             {{{8.9f, 4.5f}, {11.5f, 7.1f}}}}},
        {"search", 16.0f, 1.3f, {{arc({7, 7}, 4.3f, 0, 345), true}, {{{10.1f, 10.1f}, {13.8f, 13.8f}}}}},
        {"enlarge", 16.0f, 1.3f,
            {{{{9.4f, 2.6f}, {13.4f, 2.6f}, {13.4f, 6.6f}}}, {{{13.4f, 2.6f}, {9.2f, 6.8f}}},
             {{{6.6f, 13.4f}, {2.6f, 13.4f}, {2.6f, 9.4f}}}, {{{2.6f, 13.4f}, {6.8f, 9.2f}}}}},
        {"filmstrip", 16.0f, 1.3f,
            {{{{1.6f, 2.6f}, {14.4f, 2.6f}, {14.4f, 13.4f}, {1.6f, 13.4f}}, true}, {{{1.6f, 9.4f}, {14.4f, 9.4f}}},
             {{{5.9f, 9.4f}, {5.9f, 13.4f}}}, {{{10.1f, 9.4f}, {10.1f, 13.4f}}}}},
        {"side_by_side", 16.0f, 1.3f,
            {{{{1.6f, 3}, {6.8f, 3}, {6.8f, 13}, {1.6f, 13}}, true}, {{{9.2f, 3}, {14.4f, 3}, {14.4f, 13}, {9.2f, 13}}, true}}},
        {"group", 16.0f, 1.3f,
            {{{{1.6f, 5.4f}, {11, 5.4f}, {11, 13.4f}, {1.6f, 13.4f}}, true}, {{{4.6f, 2.6f}, {14, 2.6f}, {14, 10.6f}}}}},
        {"clipping", 16.0f, 1.3f,
            {{{{1.6f, 8}, {4.4f, 5}, {8, 3.8f}, {11.6f, 5}, {14.4f, 8}, {11.6f, 11}, {8, 12.2f}, {4.4f, 11}}, true},
             {arc({8, 8}, 1.9f, 0, 345), true}}},
        {"compare", 16.0f, 1.3f,
            {{{{1.8f, 3}, {14.2f, 3}, {14.2f, 13}, {1.8f, 13}}, true}, {{{8, 1.2f}, {8, 14.8f}}},
             {{{10.2f, 10.8f}, {12.2f, 7.4f}}}}},
        {"split", 16.0f, 1.3f,
            {{{{8, 1.6f}, {8, 14.4f}}}, {{{5.2f, 4.8f}, {2, 8}, {5.2f, 11.2f}}}, {{{10.8f, 4.8f}, {14, 8}, {10.8f, 11.2f}}}}},
        {"map", 16.0f, 1.3f,
            {{{{1.8f, 3}, {14.2f, 3}, {14.2f, 13}, {1.8f, 13}}, true}, {{{7.6f, 7.4f}, {11.8f, 7.4f}, {11.8f, 10.6f}, {7.6f, 10.6f}}, true}}},
        {"whole_photo", 16.0f, 1.5f,
            {{{{1.8f, 5.8f}, {1.8f, 2.8f}, {5.4f, 2.8f}}}, {{{10.6f, 2.8f}, {14.2f, 2.8f}, {14.2f, 5.8f}}},
             {{{14.2f, 10.2f}, {14.2f, 13.2f}, {10.6f, 13.2f}}}, {{{5.4f, 13.2f}, {1.8f, 13.2f}, {1.8f, 10.2f}}}}},
        {"split_handle", 16.0f, 1.6f,
            {{{{5.6f, 4.6f}, {2.2f, 8}, {5.6f, 11.4f}}}, {{{10.4f, 4.6f}, {13.8f, 8}, {10.4f, 11.4f}}}}},
        {"pipette", 16.0f, 1.3f,
            {{{{2.4f, 13.6f}, {3.0f, 11.0f}, {8.6f, 5.4f}, {10.6f, 7.4f}, {5.0f, 13.0f}}, true},
             {{{7.4f, 4.2f}, {11.8f, 8.6f}}},
             {{{9.8f, 6.2f}, {12.4f, 3.6f}}}}},
        {"adjust", 16.0f, 1.3f,
            {{{{2, 4.5f}, {8.2f, 4.5f}}}, {arc({10, 4.5f}, 1.8f, 0, 345), true}, {{{11.8f, 4.5f}, {14, 4.5f}}},
             {{{2, 11.5f}, {4.2f, 11.5f}}}, {arc({6, 11.5f}, 1.8f, 0, 345), true}, {{{7.8f, 11.5f}, {14, 11.5f}}}}},
        {"crop", 16.0f, 1.3f,
            {{{{4.2f, 1.4f}, {4.2f, 11.8f}, {14.6f, 11.8f}}}, {{{1.4f, 4.2f}, {11.8f, 4.2f}, {11.8f, 14.6f}}}}},
        {"spots", 16.0f, 1.3f,
            {{arc({6.2f, 9.6f}, 4.2f, 0, 345), true}, {arc({12.4f, 3.8f}, 2, 0, 345), true}}},
        {"gradients", 16.0f, 1.3f,
            {{{{1.8f, 2.8f}, {14.2f, 2.8f}, {14.2f, 13.2f}, {1.8f, 13.2f}}, true}, {{{1.8f, 6.2f}, {14.2f, 6.2f}}}, {{{1.8f, 9.0f}, {14.2f, 9.0f}}}}},
        {"swap", 16.0f, 1.3f,
            {{{{1.6f, 5}, {14, 5}}}, {{{11.2f, 2.2f}, {14, 5}, {11.2f, 7.8f}}}, {{{14.4f, 11}, {2, 11}}},
             {{{4.8f, 8.2f}, {2, 11}, {4.8f, 13.8f}}}}},
        {"turn_left", 16.0f, 1.3f,
            {{{{2.5f, 8}, {9, 8}, {9, 13.8f}, {2.5f, 13.8f}}, true}, {arc({8.4f, 7.6f}, 5, 0, -80)},
             {{{10.4f, 0.6f}, {8, 2.6f}, {10.4f, 4.8f}}}}},
        {"turn_right", 16.0f, 1.3f,
            {{{{7, 8}, {13.5f, 8}, {13.5f, 13.8f}, {7, 13.8f}}, true}, {arc({7.6f, 7.6f}, 5, 180, 260)},
             {{{5.6f, 0.6f}, {8, 2.6f}, {5.6f, 4.8f}}}}},
        {"language", 16.0f, 1.1f,
            {{arc({8, 8}, 6.2f, 0, 345), true}, {{{1.8f, 8}, {14.2f, 8}}},
             {joined({arc({3.6f, 8}, 7.6f, -54, 54), arc({12.4f, 8}, 7.6f, 126, 234)}), true}}},
        {"screen", 16.0f, 1.2f,
            {{{{1.6f, 2.8f}, {14.4f, 2.8f}, {14.4f, 11}, {1.6f, 11}}, true}, {{{8, 11}, {8, 13.6f}}}, {{{5, 13.6f}, {11, 13.6f}}}}},
        {"info", 16.0f, 1.3f,
            {{arc({8, 8}, 6.2f, 0, 345), true}, {{{8, 7.2f}, {8, 11.4f}}}, {{{8, 4.5f}, {8, 5.8f}}}}},
        {"settings", 16.0f, 1.3f, {{arc({8, 8}, 2.1f, 0, 345), true}, {gearPoints({8, 8}, 6.4f, 4.9f), true}}},
        {"help", 16.0f, 1.3f,
            {{arc({8, 8}, 6.2f, 0, 345), true}, {joined({arc({8, 6.5f}, 1.9f, 180, 430), {{8, 9.7f}}})}, {{{8, 11.2f}, {8, 11.9f}}}}},
        {"export", 16.0f, 1.3f,
            {{{{8, 9.8f}, {8, 2.2f}}}, {{{4.9f, 5.2f}, {8, 2.1f}, {11.1f, 5.2f}}},
             {{{2.4f, 9.6f}, {2.4f, 13.6f}, {13.6f, 13.6f}, {13.6f, 9.6f}}}}},
        {"import", 16.0f, 1.3f,
            {{{{8, 2.2f}, {8, 9.8f}}}, {{{4.9f, 6.8f}, {8, 9.9f}, {11.1f, 6.8f}}},
             {{{2.4f, 9.6f}, {2.4f, 13.6f}, {13.6f, 13.6f}, {13.6f, 9.6f}}}}},
        {"copy", 16.0f, 1.3f,
            {{{{5.8f, 5.8f}, {13.8f, 5.8f}, {13.8f, 13.8f}, {5.8f, 13.8f}}, true},
             {{{10.2f, 2.2f}, {2.2f, 2.2f}, {2.2f, 10.2f}}}}},
        {"paste", 16.0f, 1.3f,
            {{{{5.4f, 3.4f}, {2.8f, 3.4f}, {2.8f, 14}, {13.2f, 14}, {13.2f, 3.4f}, {10.6f, 3.4f}}},
             {{{5.4f, 1.8f}, {10.6f, 1.8f}, {10.6f, 5}, {5.4f, 5}}, true}, {{{5.6f, 9.4f}, {10.4f, 9.4f}}}}},
        {"white_balance", 16.0f, 1.3f,
            {{joined({{{6.2f, 9.4f}}, arc({8, 3.4f}, 1.8f, 180, 360), {{9.8f, 9.4f}}, arc({8, 11.8f}, 3, -53, 233)}), true},
             {{{8, 6.4f}, {8, 11.4f}}}}},
        {"light", 16.0f, 1.3f,
            {{arc({8, 8}, 2.9f, 0, 345), true}, {{{13, 8}, {14.7f, 8}}}, {{{11.5f, 11.5f}, {12.7f, 12.7f}}}, {{{8, 13}, {8, 14.7f}}},
             {{{4.5f, 11.5f}, {3.3f, 12.7f}}}, {{{3, 8}, {1.3f, 8}}}, {{{4.5f, 4.5f}, {3.3f, 3.3f}}}, {{{8, 3}, {8, 1.3f}}},
             {{{11.5f, 4.5f}, {12.7f, 3.3f}}}}},
        {"curve", 16.0f, 1.3f,
            {{{{2.4f, 2.4f}, {2.4f, 13.6f}, {13.6f, 13.6f}}},
             {{{4.6f, 11.4f}, {6.3f, 11.1f}, {7.4f, 10.2f}, {8.2f, 8.8f}, {8.9f, 7.1f}, {9.8f, 5.5f}, {11.1f, 4.5f}, {13, 4}}}}},
        {"colour", 16.0f, 1.3f,
            {{arc({8, 5.7f}, 3.6f, 0, 345), true}, {arc({5.6f, 9.9f}, 3.6f, 0, 345), true}, {arc({10.4f, 9.9f}, 3.6f, 0, 345), true}}},
        {"detail", 16.0f, 1.3f, {{{{8, 2.2f}, {14, 13}, {2, 13}}, true}, {{{8, 6.2f}, {10.6f, 11}, {5.4f, 11}}, true}}},
        {"lens", 16.0f, 1.3f,
            {{arc({8, 8}, 6, 0, 345), true}, {arc({8, 8}, 3, 0, 345), true}, {arc({8, 8}, 1.6f, -90, 0)}}},
        {"more", 16.0f, 1.3f,
            {{arc({8, 3.4f}, 0.7f, 0, 345), true}, {arc({8, 8}, 0.7f, 0, 345), true}, {arc({8, 12.6f}, 0.7f, 0, 345), true}}},
        {"presets", 16.0f, 1.3f, {{{{3.8f, 2.2f}, {12.2f, 2.2f}, {12.2f, 13.8f}, {8, 10.6f}, {3.8f, 13.8f}}, true}}},
        {"shadows", 10.0f, 1.2f, {{{{1.5f, 2.0f}, {8.5f, 8.5f}, {1.5f, 8.5f}}, true}}},
        {"highlights", 10.0f, 1.2f, {{{{1.5f, 1.5f}, {8.5f, 1.5f}, {8.5f, 8.0f}}, true}}},
        {"check", 10.0f, 1.3f, {{{{1.4f, 5.4f}, {4.0f, 8.0f}, {8.8f, 2.4f}}}}},
        {"select", 16.0f, 1.2f, {{arc({8, 8}, 6.4f, 0, 360)}, {{{5.0f, 8.2f}, {7.2f, 10.4f}, {11.2f, 5.8f}}}}},
        {"back", 16.0f, 1.4f, {{{{13.4f, 8}, {2.8f, 8}}}, {{{7.2f, 3.6f}, {2.8f, 8}, {7.2f, 12.4f}}}}},
        {"follow", 16.0f, 1.3f, {{{{1.8f, 8}, {10.4f, 8}}}, {{{7, 4.4f}, {10.6f, 8}, {7, 11.6f}}}, {{{13.8f, 3.4f}, {13.8f, 12.6f}}}}},
        {"previous", 10.0f, 1.2f, {{{{6.4f, 1.6f}, {3.0f, 5.0f}, {6.4f, 8.4f}}}}},
        {"next", 10.0f, 1.2f, {{{{3.6f, 1.6f}, {7.0f, 5.0f}, {3.6f, 8.4f}}}}},
        {"up", 10.0f, 1.2f, {{{{1.8f, 6.4f}, {5.0f, 3.2f}, {8.2f, 6.4f}}}}},
        {"down", 10.0f, 1.2f, {{{{1.8f, 3.6f}, {5.0f, 6.8f}, {8.2f, 3.6f}}}}},
        {"broken", 16.0f, 0.9f,
            {{{{1.5f, 3}, {14.5f, 3}, {14.5f, 13}, {1.5f, 13}}, true}, {{{5.8f, 5.8f}, {10.2f, 10.2f}}},
             {{{10.2f, 5.8f}, {5.8f, 10.2f}}}}},
        {"dismiss", 10.0f, 1.2f, {{{{1.5f, 1.5f}, {8.5f, 8.5f}}}, {{{8.5f, 1.5f}, {1.5f, 8.5f}}}}},
        {"minimise", 10.0f, 1.0f, {{{{0, 5.5f}, {10, 5.5f}}}}},
        {"maximise", 10.0f, 1.0f, {{{{0.5f, 0.5f}, {9.5f, 0.5f}, {9.5f, 9.5f}, {0.5f, 9.5f}}, true}}},
        {"restore", 10.0f, 1.0f,
            {{{{0.5f, 2.5f}, {7.5f, 2.5f}, {7.5f, 9.5f}, {0.5f, 9.5f}}, true},
             {{{2.5f, 2.5f}, {2.5f, 0.5f}, {9.5f, 0.5f}, {9.5f, 7.5f}, {7.5f, 7.5f}}}}},
        {"close", 10.0f, 1.0f, {{{{0.5f, 0.5f}, {9.5f, 9.5f}}}, {{{9.5f, 0.5f}, {0.5f, 9.5f}}}}},
    };
    return all;
}

const Drawing * find(std::string_view name)
{
    const auto it = std::ranges::find(drawings(), name, &Drawing::name);
    return it == drawings().end() ? nullptr : &*it;
}
}

RMLUI_RTTI_Define(IconElement)

bool IconElement::isKnown(std::string_view name)
{
    return find(name);
}

void IconElement::OnResize()
{
    m_outdated = true;
}

void IconElement::OnPropertyChange(const Rml::PropertyIdSet & changed)
{
    Element::OnPropertyChange(changed);
    if (changed.Contains(Rml::PropertyId::Color) || changed.Contains(Rml::PropertyId::Opacity))
        m_outdated = true;
}

void IconElement::OnAttributeChange(const Rml::ElementAttributes & changed)
{
    Element::OnAttributeChange(changed);
    m_outdated = true;
}

void IconElement::OnRender()
{
    if (m_outdated)
    {
        m_outdated = false;
        Rml::Mesh mesh = m_geometry.Release(Rml::Geometry::ReleaseMode::ClearMesh);
        if (const Drawing * drawing = find(GetAttribute<Rml::String>("name", "")))
        {
            const float scale = GetBox().GetSize().x / drawing->grid;
            const auto colour = GetComputedValues().color().ToPremultiplied(GetComputedValues().opacity());
            for (const Line & line : drawing->lines)
            {
                Points points = line.points;
                for (Rml::Vector2f & point : points)
                    point *= scale;
                if (line.centre)
                    addShape(mesh, points, *line.centre * scale, colour);
                addLine(mesh, points, line.closed, drawing->width * scale, colour);
            }
        }
        m_geometry = GetRenderManager()->MakeGeometry(std::move(mesh));
    }
    m_geometry.Render(GetAbsoluteOffset(Rml::BoxArea::Content).Round());
}
}
