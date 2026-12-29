#version 450
// A corner of the 3D view, see Scene.
layout(push_constant) uniform Shift { vec2 shift; float sharper; };
layout(location = 0) in vec4 position;
layout(location = 1) in vec2 texture_at;
layout(location = 2) in vec3 light;
layout(location = 0) out vec2 at;
layout(location = 1) out vec3 light_here;
void main() {
    gl_Position = position + vec4(shift * position.w, 0, 0); // less than a pixel, see Enlarger
    at = texture_at;
    light_here = light;
}
