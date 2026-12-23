#pragma once

#include <span>
#include <RmlUi/Core/Mesh.h>

namespace desktop
{
/// Soft edges make the line smooth also without multisampling.
void addLine(Rml::Mesh & mesh, std::span<const Rml::Vector2f> points, bool closed, float width,
    Rml::ColourbPremultiplied colour);
/// The area between a line that goes to the right and the bottom. The colour changes from the line downwards.
void addArea(Rml::Mesh & mesh, std::span<const Rml::Vector2f> line, float bottom, Rml::ColourbPremultiplied upper,
    Rml::ColourbPremultiplied lower);
}
