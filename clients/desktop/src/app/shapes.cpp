#include "app/shapes.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace desktop
{
namespace
{
const Rml::Colourb SHADOW(0, 0, 0, 130);
constexpr float LINE_WIDTH = 1.5f; /// dp
constexpr float SHADOW_WIDTH = 3.5f; /// dp
}

void addLine(Rml::Mesh & mesh, std::span<const Rml::Vector2f> points, bool closed, float width,
    Rml::ColourbPremultiplied colour)
{
    const Rml::ColourbPremultiplied clear(0, 0, 0, 0);
    const float inner = std::max(0.0f, width * 0.5f - 0.5f);
    const float outer = width * 0.5f + 0.5f;
    const int count = int(points.size());
    const int base = int(mesh.vertices.size());
    const auto direction = [&](int from) {
        const Rml::Vector2f step = points[(from + 1) % count] - points[from % count];
        return step.Normalise();
    };
    for (int i = 0; i < count; ++i)
    {
        const Rml::Vector2f before = i > 0 || closed ? direction(i + count - 1) : direction(0);
        const Rml::Vector2f after = i + 1 < count || closed ? direction(i) : direction(count - 2);
        const Rml::Vector2f middle = (before + after).Normalise();
        const Rml::Vector2f normal(-middle.y, middle.x);
        const float corner = std::max(0.4f, normal.DotProduct({-before.y, before.x}));
        const Rml::Vector2f side = normal * (1.0f / corner);
        const Rml::Vector2f point = points[i];
        mesh.vertices.push_back({point - side * outer, clear, {}});
        mesh.vertices.push_back({point - side * inner, colour, {}});
        mesh.vertices.push_back({point + side * inner, colour, {}});
        mesh.vertices.push_back({point + side * outer, clear, {}});
    }
    for (int i = 0; i < (closed ? count : count - 1); ++i)
    {
        const int from = base + i * 4;
        const int to = base + (i + 1) % count * 4;
        for (int band = 0; band < 3; ++band)
            mesh.indices.insert(mesh.indices.end(), {from + band, from + band + 1, to + band + 1, from + band,
                                                     to + band + 1, to + band});
    }
}

void addShape(Rml::Mesh & mesh, std::span<const Rml::Vector2f> outline, Rml::Vector2f centre,
    Rml::ColourbPremultiplied colour)
{
    const int base = int(mesh.vertices.size());
    const int count = int(outline.size());
    mesh.vertices.push_back({centre, colour, {}});
    for (int i = 0; i < count; ++i)
    {
        mesh.vertices.push_back({outline[size_t(i)], colour, {}});
        mesh.indices.insert(mesh.indices.end(), {base, base + 1 + i, base + 1 + (i + 1) % count});
    }
}

void addLineOnPhoto(Rml::Mesh & mesh, std::span<const Rml::Vector2f> points, bool closed, float dp, Rml::Colourb colour)
{
    addLine(mesh, points, closed, SHADOW_WIDTH * dp, SHADOW.ToPremultiplied());
    addLine(mesh, points, closed, LINE_WIDTH * dp, colour.ToPremultiplied());
}

std::vector<Rml::Vector2f> circlePoints(Rml::Vector2f centre, float radius)
{
    std::vector<Rml::Vector2f> points(size_t(std::clamp(radius * 1.5f, 24.0f, 160.0f)));
    for (size_t i = 0; i < points.size(); ++i)
    {
        const float angle = 2.0f * std::numbers::pi_v<float> * float(i) / float(points.size());
        points[i] = centre + Rml::Vector2f(std::cos(angle), std::sin(angle)) * radius;
    }
    return points;
}

std::vector<Rml::Vector2f> starPoints(Rml::Vector2f centre, float outer, float inner)
{
    std::vector<Rml::Vector2f> points;
    for (int i = 0; i < 10; ++i)
    {
        const float angle = (float(i) * 36.0f - 90.0f) * std::numbers::pi_v<float> / 180.0f;
        points.push_back(centre + Rml::Vector2f(std::cos(angle), std::sin(angle)) * (i % 2 == 0 ? outer : inner));
    }
    return points;
}

void addArea(Rml::Mesh & mesh, std::span<const Rml::Vector2f> line, float bottom, Rml::ColourbPremultiplied upper,
    Rml::ColourbPremultiplied lower)
{
    for (size_t i = 0; i < line.size(); ++i)
    {
        const int base = int(mesh.vertices.size());
        mesh.vertices.push_back({line[i], upper, {}});
        mesh.vertices.push_back({{line[i].x, bottom}, lower, {}});
        if (i > 0)
            mesh.indices.insert(mesh.indices.end(), {base - 2, base, base + 1, base - 2, base + 1, base - 1});
    }
}
}
