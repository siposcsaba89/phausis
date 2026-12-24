#version 450
#extension GL_GOOGLE_include_directive : require
#include "to_screen.glsl"
layout(set = 0, binding = 0) uniform sampler2D image;
layout(location = 0) in vec4 colour;
layout(location = 1) in vec2 uv;
layout(location = 0) out vec4 result;
void main()
{
    vec4 pixel = texture(image, uv);
    if (max(pixel.r, max(pixel.g, pixel.b)) > 254.5 / 255.0)
        pixel = vec4(0.94, 0.25, 0.22, 1.0);
    else if (min(pixel.r, min(pixel.g, pixel.b)) < 0.5 / 255.0)
        pixel = vec4(0.27, 0.47, 1.0, 1.0);
    result = toScreen(colour * pixel);
}
