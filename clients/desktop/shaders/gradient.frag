#version 450
#extension GL_GOOGLE_include_directive : require
#include "to_screen.glsl"
#define LINEAR 0
#define RADIAL 1
#define CONIC 2
layout(set = 0, binding = 0, std140) uniform Gradient {
    vec4 colours[16];
    vec4 positions[4];
    vec2 p;
    vec2 v;
    int kind;
    int repeating;
    int count;
} gradient;
layout(location = 0) in vec4 colour;
layout(location = 1) in vec2 uv;
layout(location = 0) out vec4 result;
float stop(int i) { return gradient.positions[i / 4][i % 4]; }
void main()
{
    const vec2 d = uv - gradient.p;
    float t = 0.0;
    if (gradient.kind == LINEAR)
        t = dot(gradient.v, d) / dot(gradient.v, gradient.v);
    else if (gradient.kind == RADIAL)
        t = length(gradient.v * d);
    else {
        const vec2 r = mat2(gradient.v.x, -gradient.v.y, gradient.v.y, gradient.v.x) * d;
        t = 0.5 + atan(-r.x, r.y) / 6.2831853;
    }
    if (gradient.repeating != 0) {
        const float first = stop(0);
        t = first + mod(t - first, stop(gradient.count - 1) - first);
    }
    vec4 mixed = gradient.colours[0];
    for (int i = 1; i < gradient.count; ++i)
        mixed = mix(mixed, gradient.colours[i], smoothstep(stop(i - 1), stop(i), t));
    result = toScreen(colour * mixed);
}
