#version 450
// The 3D view: a texture in its light.
layout(binding = 0) uniform sampler2D image;
layout(push_constant) uniform Shift { vec2 shift; float sharper; };
layout(location = 0) in vec2 at;
layout(location = 1) in vec3 light;
layout(location = 0) out vec4 result;
void main() {
    const vec4 colour = texture(image, at, sharper);
    // How many samples of the pixel are covered. Steeper than the texture, so that edges stay sharp.
    const float cover = clamp((colour.a - 0.5) / max(fwidth(colour.a), 0.001) + 0.5, 0, 1);
    if (cover == 0) discard;
    result = vec4(colour.rgb * light, cover);
}
