#version 450
#extension GL_GOOGLE_include_directive : require
#include "to_screen.glsl"
layout(location = 0) in vec4 colour;
layout(location = 0) out vec4 result;
void main() { result = toScreen(colour); }
