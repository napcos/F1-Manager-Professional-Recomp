#version 450
// Like edges_row in upscale.cpp: the direction in which brightness changes,
// and how much this looks like an edge and not like a thin line or noise.
layout(binding = 3) uniform sampler2D smoothed;
layout(location = 0) out vec4 result;

float light(ivec2 at) { return dot(texelFetch(smoothed, clamp(at, ivec2(0), textureSize(smoothed, 0) - 1), 0).rgb, vec3(0.5, 1, 0.5)); }

float edge(float before, float centre, float after) {
    const float steepest = max(abs(after - centre), abs(centre - before));
    const float share = steepest > 0 ? min(abs(after - before) / steepest, 1) : 0;
    return share * share;
}

void main() {
    const ivec2 at = ivec2(gl_FragCoord.xy);
    const float a = light(at - ivec2(0, 1)), b = light(at - ivec2(1, 0)), c = light(at), d = light(at + ivec2(1, 0)), e = light(at + ivec2(0, 1));
    result = vec4(d - b, e - a, edge(b, c, d) + edge(a, c, e), 0);
}
