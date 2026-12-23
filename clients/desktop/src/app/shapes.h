#pragma once

#include <span>
#include <vector>
#include <RmlUi/Core/Mesh.h>

namespace desktop
{
/// Soft edges make the line smooth also without multisampling.
void addLine(Rml::Mesh & mesh, std::span<const Rml::Vector2f> points, bool closed, float width,
    Rml::ColourbPremultiplied colour);
/// The centre must see all of the outline. The edge is hard, so a line around it belongs to it.
void addShape(Rml::Mesh & mesh, std::span<const Rml::Vector2f> outline, Rml::Vector2f centre,
    Rml::ColourbPremultiplied colour);
std::vector<Rml::Vector2f> starPoints(Rml::Vector2f centre, float outer, float inner);
/// The area between a line that goes to the right and the bottom. The colour changes from the line downwards.
void addArea(Rml::Mesh & mesh, std::span<const Rml::Vector2f> line, float bottom, Rml::ColourbPremultiplied upper,
    Rml::ColourbPremultiplied lower);
}
