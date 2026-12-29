#version 450
// A corner of the 3D view, see Scene.
layout(location = 0) in vec4 position;
layout(location = 1) in vec2 texture_at;
layout(location = 2) in vec3 light;
layout(location = 0) out vec2 at;
layout(location = 1) out vec3 light_here;
void main() {
    gl_Position = position;
    at = texture_at;
    light_here = light;
}
