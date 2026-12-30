// What the shaders for ray tracing share, see rays.cpp.
#extension GL_EXT_ray_query : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_scalar_block_layout : require

const uint plain = 0, plant = 1, car = 2, water = 3, road = 4, glass = 5; // as World::Kind
const uint nothing = 99; // where a ray leaves the world
const float farthest = 6000;

layout(set = 0, binding = 0, scalar) uniform Frame {
    vec4 camera[3];     // rows: from the camera to the world
    vec2 lens;          // half of what it shows across and down, one metre away
    vec2 sky_at;        // where straight ahead (-z) and level is in the picture of the sky
    vec2 sky_scale;     // of that for each radian
    vec3 sun;           // the way to it
    float sun_light;    // 0 to 1; clouds take it away
    vec3 sky_light;     // the colour of the sky picture in general
    float sun_size;     // how blurred shadows get with the distance
    vec3 below_sky;
    float wet;          // 0 to 1, how much roads mirror
    vec3 sky_shade;     // the light of the texture of the sky
    int sky;            // its texture, or -1
    float time;         // in seconds
    int shadow_rays, corner_rays, mirror_rays;
    int divide;         // pixels of the view, across and down, for one of the light
    int lights, mirrors; // whether they are wanted
    // For an enlarger, see enlarger.hpp:
    int moves;          // whether it wants to know what has moved
    vec2 jitter;        // how far the view is off its place, in views
    vec2 grain;         // makes the noise different each time
    vec2 sky_moved;     // from its place in the last picture to the one now, in views
    vec2 lens_before;   // these two as in the last picture
    vec4 camera_before[3];
};
layout(set = 0, binding = 1) uniform accelerationStructureEXT world;
struct Triangle {
    vec2 at[3];
    vec3 normals[3];
    uint material;
    float detail, unused;
};
layout(set = 0, binding = 2, scalar) readonly buffer Triangles { Triangle triangles[]; };
struct Thing {
    uint first_triangle, first_material;
    vec4 before[3]; // its place in the last picture, in rows
};
layout(set = 0, binding = 3, scalar) readonly buffer Things { Thing things[]; };
struct Material {
    float at[6];
    vec3 light;
    int image;
    uint kind;
};
layout(set = 0, binding = 4, scalar) readonly buffer Materials { Material materials[]; };
layout(set = 0, binding = 5) uniform sampler2D view;                      // as the graphics card drew it
layout(set = 0, binding = 6, rgba32f) uniform image2D seen;               // for each pixel: normal (2), distance, kind; no distance for the sky
layout(set = 0, binding = 7, rgba16f) uniform image2D mirrored;           // what it mirrors, and how much
layout(set = 0, binding = 8, rgba16f) uniform image2D light;              // sun, light from around
layout(set = 0, binding = 9, rgba16f) uniform image2D light_between;      // while it is smoothed
layout(set = 0, binding = 10, rgba8) uniform writeonly image2D finished;
layout(set = 0, binding = 11) uniform sampler2D images[];
layout(set = 0, binding = 12, r32f) uniform writeonly image2D depth;      // 1 close to the camera, 0 at the end of the world
layout(set = 0, binding = 13, rg16f) uniform writeonly image2D motion;    // from each pixel to where it was, in pixels
layout(push_constant) uniform Step { int step_size; int from_between; };

struct Hit {
    float far;
    uint kind;
    vec3 colour, normal;
    vec3 before; // where that place was in the last picture
};

// Directions in two numbers.
vec2 pack(vec3 n) {
    n /= abs(n.x) + abs(n.y) + abs(n.z);
    return n.z >= 0 ? n.xy : (1 - abs(n.yx)) * vec2(n.x >= 0 ? 1 : -1, n.y >= 0 ? 1 : -1);
}
vec3 unpack(vec2 p) {
    vec3 n = vec3(p, 1 - abs(p.x) - abs(p.y));
    if (n.z < 0) n.xy = (1 - abs(n.yx)) * vec2(n.x >= 0 ? 1 : -1, n.y >= 0 ? 1 : -1);
    return normalize(n);
}

vec3 eye() { return vec3(camera[0].w, camera[1].w, camera[2].w); }
// Through a place of the view, 0 to 1. One long along the camera's own direction.
vec3 through(vec2 place) {
    place -= jitter;
    const vec3 way = vec3((place.x * 2 - 1) * lens.x, (1 - place.y * 2) * lens.y, -1);
    return vec3(dot(camera[0].xyz, way), dot(camera[1].xyz, way), dot(camera[2].xyz, way));
}

// How large the picture of a ray is after this distance, in metres.
float spread_of(float far) { return far * lens.y * 2 / float(imageSize(finished).y); }

vec4 look_up(Triangle t, Material m, vec2 corners, float size) {
    if (m.image < 0) return vec4(m.light, 1);
    const vec2 own = t.at[0] * (1 - corners.x - corners.y) + t.at[1] * corners.x + t.at[2] * corners.y;
    const vec2 at = vec2(own.x * m.at[0] + own.y * m.at[2] + m.at[4], own.x * m.at[1] + own.y * m.at[3] + m.at[5]);
    const vec2 pixels = vec2(textureSize(images[nonuniformEXT(m.image)], 0));
    const float level = log2(max(t.detail * sqrt(pixels.x * pixels.y) * size, 1));
    vec4 colour = textureLod(images[nonuniformEXT(m.image)], at, level);
    colour.rgb *= m.light;
    return colour;
}

// Goes through the empty pixels of trees.
#define TRACE(query, flags, from, nearest, way, distance, size)                                                                             \
    rayQueryInitializeEXT(query, world, flags, 0xff, from, nearest, way, distance);                                                         \
    while (rayQueryProceedEXT(query)) {                                                                                                     \
        const Thing thing = things[rayQueryGetIntersectionInstanceIdEXT(query, false)];                                                     \
        const Triangle t = triangles[thing.first_triangle + rayQueryGetIntersectionPrimitiveIndexEXT(query, false) +                        \
                                     (rayQueryGetIntersectionGeometryIndexEXT(query, false) == 0 ? 0 : rayQueryGetIntersectionInstanceCustomIndexEXT(query, false))]; \
        if (look_up(t, materials[thing.first_material + t.material], rayQueryGetIntersectionBarycentricsEXT(query, false), size).a >= 0.5)   \
            rayQueryConfirmIntersectionEXT(query);                                                                                          \
    }

Hit trace(vec3 from, float nearest, vec3 way, float more_spread) {
    rayQueryEXT query;
    TRACE(query, gl_RayFlagsNoneEXT, from, nearest, way, farthest, spread_of(rayQueryGetIntersectionTEXT(query, false)) + more_spread)
    Hit hit;
    hit.kind = nothing, hit.far = farthest;
    hit.colour = hit.normal = hit.before = vec3(0);
    if (rayQueryGetIntersectionTypeEXT(query, true) == gl_RayQueryCommittedIntersectionNoneEXT) return hit;
    hit.far = rayQueryGetIntersectionTEXT(query, true);
    const Thing thing = things[rayQueryGetIntersectionInstanceIdEXT(query, true)];
    const Triangle t = triangles[thing.first_triangle + rayQueryGetIntersectionPrimitiveIndexEXT(query, true) +
                                 (rayQueryGetIntersectionGeometryIndexEXT(query, true) == 0 ? 0 : rayQueryGetIntersectionInstanceCustomIndexEXT(query, true))];
    const Material m = materials[thing.first_material + t.material];
    const vec2 corners = rayQueryGetIntersectionBarycentricsEXT(query, true);
    hit.kind = m.kind;
    if (moves != 0) {
        const vec4 own = vec4(rayQueryGetIntersectionWorldToObjectEXT(query, true) * vec4(from + way * hit.far, 1), 1);
        hit.before = vec3(dot(thing.before[0], own), dot(thing.before[1], own), dot(thing.before[2], own));
    }
    hit.colour = look_up(t, m, corners, spread_of(hit.far) + more_spread).rgb;
    const mat3 turn = mat3(rayQueryGetIntersectionObjectToWorldEXT(query, true));
    hit.normal = normalize(turn * (t.normals[0] * (1 - corners.x - corners.y) + t.normals[1] * corners.x + t.normals[2] * corners.y));
    if (dot(hit.normal, way) > 0) hit.normal = -hit.normal;
    return hit;
}

// Whether something is within that distance.
bool blocked(vec3 from, float nearest, vec3 way, float distance, float size) {
    rayQueryEXT query;
    TRACE(query, gl_RayFlagsTerminateOnFirstHitEXT, from, nearest, way, distance, size)
    return rayQueryGetIntersectionTypeEXT(query, true) != gl_RayQueryCommittedIntersectionNoneEXT;
}

vec3 sky_colour(vec3 way) {
    vec3 colour = sky_light;
    const float up = asin(clamp(way.y, -1, 1));
    if (sky >= 0) {
        const vec2 at = sky_at + vec2(atan(way.x, -way.z), -up) * sky_scale;
        if (at.y >= 1) colour = below_sky;
        else colour = textureLod(images[sky], vec2(at.x, max(at.y, 0.01)), 2).rgb * sky_shade;
    }
    return colour;
}

// How light a surface is: 1 is as in the game's own picture.
vec3 lit(uint kind, vec3 normal, float in_sun, float around) {
    const float level = max(sun.y, 0.3);
    float turned = kind == plant ? 0.85 : clamp(dot(normal, sun) / level, 0, 1.5);
    if (kind == car) turned = mix(turned, 1, 0.25), around = around * 0.85 + 0.35; // they get light from the ground too
    const vec3 from_sky = mix(vec3(1), vec3(0.44, 0.50, 0.60), sun_light);
    const vec3 from_sun = vec3(0.76, 0.68, 0.55) * sun_light;
    return from_sky * around + from_sun * turned * in_sun;
}

// Two numbers for each pixel and ray, spread evenly.
vec2 spread_numbers(ivec2 pixel, int i, float seed) {
    const float noise = fract(52.9829189 * fract(dot(vec2(pixel) + seed * 5.588238, vec2(0.06711056, 0.00583715))));
    const float other = fract(52.9829189 * fract(dot(vec2(pixel.yx) + seed * 3.17 + 47, vec2(0.06711056, 0.00583715))));
    return fract(vec2(noise, other) + grain + float(i) * vec2(0.7548776662, 0.5698402910));
}
mat3 around_axis(vec3 n) {
    const vec3 side = normalize(cross(abs(n.y) < 0.9 ? vec3(0, 1, 0) : vec3(1, 0, 0), n));
    return mat3(side, cross(n, side), n);
}
