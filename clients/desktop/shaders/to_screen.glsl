/// From sRGB to the colours of the screen. Without a conversion the compiler of the driver removes it.
layout(constant_id = 0) const bool CONVERTS = false;
layout(constant_id = 1) const float RED_RED = 1.0;
layout(constant_id = 2) const float RED_GREEN = 0.0;
layout(constant_id = 3) const float RED_BLUE = 0.0;
layout(constant_id = 4) const float GREEN_RED = 0.0;
layout(constant_id = 5) const float GREEN_GREEN = 1.0;
layout(constant_id = 6) const float GREEN_BLUE = 0.0;
layout(constant_id = 7) const float BLUE_RED = 0.0;
layout(constant_id = 8) const float BLUE_GREEN = 0.0;
layout(constant_id = 9) const float BLUE_BLUE = 1.0;

vec3 toLinear(vec3 value)
{
    return mix(value / 12.92, pow((value + 0.055) / 1.055, vec3(2.4)), greaterThan(value, vec3(0.04045)));
}

vec3 fromLinear(vec3 linear)
{
    return mix(linear * 12.92, 1.055 * pow(linear, vec3(1.0 / 2.4)) - 0.055, greaterThan(linear, vec3(0.0031308)));
}

/// The colour is multiplied by its alpha, except without alpha: then it is added to what is there. Greys are left out, so they keep exactly their numbers.
vec4 toScreen(vec4 colour)
{
    if (!CONVERTS || (colour.r == colour.g && colour.g == colour.b))
        return colour;
    const float alpha = colour.a > 0.0 ? colour.a : 1.0;
    const vec3 linear = toLinear(min(colour.rgb / alpha, vec3(1.0)));
    const vec3 converted = vec3(dot(vec3(RED_RED, RED_GREEN, RED_BLUE), linear),
        dot(vec3(GREEN_RED, GREEN_GREEN, GREEN_BLUE), linear), dot(vec3(BLUE_RED, BLUE_GREEN, BLUE_BLUE), linear));
    return vec4(fromLinear(clamp(converted, 0.0, 1.0)) * alpha, colour.a);
}
