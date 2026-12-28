#version 450
// Like enlarge_row in upscale.cpp: a Lanczos-like filter over 12 pixels, turned
// and stretched along the edge. After AMD's FidelityFX Super Resolution 1.
layout(binding = 3) uniform sampler2D smoothed;
layout(binding = 4) uniform sampler2D edges;
layout(location = 0) out vec4 result;
layout(push_constant) uniform Target { vec2 size; } target;

ivec2 last;
vec3 pixel(ivec2 at) { return texelFetch(smoothed, clamp(at, ivec2(0), last), 0).rgb; }
vec3 edge_at(ivec2 at) { return texelFetch(edges, clamp(at, ivec2(0), last), 0).rgb; }

void main() {
    last = textureSize(smoothed, 0) - 1;
    const vec2 at = gl_FragCoord.xy * vec2(last + 1) / target.size - 0.5, part = fract(at);
    const ivec2 whole = ivec2(floor(at));
    const vec3 edge = mix(mix(edge_at(whole), edge_at(whole + ivec2(1, 0)), part.x),
                          mix(edge_at(whole + ivec2(0, 1)), edge_at(whole + ivec2(1, 1)), part.x), part.y);
    const float size = dot(edge.xy, edge.xy);
    const vec2 direction = size < 1 / 32768.0 ? vec2(1, 0) : edge.xy / sqrt(size);
    const float strength = edge.z * 0.5 * (edge.z * 0.5);
    const float along = 1 + (1 / max(abs(direction.x), abs(direction.y)) - 1) * strength, across = 1 - 0.5 * strength;
    const float lobe = 0.5 + (0.21 - 0.5) * strength;

    vec3 sum = vec3(0), lowest = vec3(1), highest = vec3(0);
    float weights = 0;
    for (int y = -1; y <= 2; ++y) {
        for (int x = -1; x <= 2; ++x) {
            const bool outside_x = x == -1 || x == 2, outside_y = y == -1 || y == 2;
            if (outside_x && outside_y) continue;
            const vec3 colour = pixel(whole + ivec2(x, y));
            const vec2 o = vec2(x, y) - part;
            const vec2 v = vec2(dot(o, direction) * along, dot(o, vec2(-direction.y, direction.x)) * across);
            const float d = min(dot(v, v), 1 / lobe);
            const float base = 0.4 * d - 1, window = lobe * d - 1;
            const float w = (25 / 16.0 * base * base - 9 / 16.0) * window * window;
            sum += colour * w;
            weights += w;
            // No brighter or darker than the four pixels around, or edges get halos.
            if (!outside_x && !outside_y) lowest = min(lowest, colour), highest = max(highest, colour);
        }
    }
    result = vec4(clamp(sum / weights, lowest, highest), 1);
}
