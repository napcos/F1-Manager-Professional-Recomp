#version 450
// Like smooth_row in upscale.cpp: averages each pixel with those around it
// that have a similar colour.
layout(binding = 1) uniform sampler2D source;
layout(location = 0) out vec4 result;

void main() {
    const float reach = 1 / 0.10; // squared distance between colours that no longer count as similar
    const ivec2 at = ivec2(gl_FragCoord.xy), last = textureSize(source, 0) - 1;
    const vec3 centre = texelFetch(source, at, 0).rgb;
    vec3 sum = vec3(0);
    float weights = 0;
    for (int y = -2; y <= 2; ++y) {
        for (int x = -2; x <= 2; ++x) {
            const vec3 colour = texelFetch(source, clamp(at + ivec2(x, y), ivec2(0), last), 0).rgb, d = colour - centre;
            float w = max(1 - dot(d, d) * reach, 0);
            w *= w * exp(-float(x * x + y * y) / 3);
            weights += w;
            sum += colour * w;
        }
    }
    result = vec4(sum / weights, 1);
}
