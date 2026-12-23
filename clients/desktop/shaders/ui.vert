#version 450
layout(push_constant) uniform Constants { mat4 transform; vec2 translation; } constants;
layout(location = 0) in vec2 in_position;
layout(location = 1) in vec4 in_colour;
layout(location = 2) in vec2 in_uv;
layout(location = 0) out vec4 colour;
layout(location = 1) out vec2 uv;
void main()
{
    colour = in_colour;
    uv = in_uv;
    gl_Position = constants.transform * vec4(in_position + constants.translation, 0, 1);
}
