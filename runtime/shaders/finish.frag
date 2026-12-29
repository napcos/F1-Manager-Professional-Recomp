#version 450
// The finished window: the enlarged picture sharpened as in upscale.cpp, the
// high-definition scenery around and behind it as in Scenery::blend, and the
// menu in front.
layout(binding = 0, std140) uniform Settings {
    ivec4 picture;       // left, top, width, height in the window, wings included
    ivec4 panel;         // the same for the menu; no width without one
    ivec4 film_box;      // left, top, right, bottom in pixels of the game
    ivec4 icon_boxes[8]; // the same
    float light;         // less than 1 behind the menu
    float brightness;    // of the scenery
    int filter_kind;     // 0: HD, 1: blended pixels, 2: square pixels
    int shows;           // which of these there are:
    int lit;             // a bit for each icon
    int wing;            // width of each wing in the window
    int wing_units;      // and in pixels of the game
    int sprites;         // whether there are any
    vec4 team[256];      // its colours
    ivec4 view;          // of the track: left, top, width, height in the picture; no width without it
    // A wide view: its former left and right edge, and the rows, from the first to before the last, in which
    // everything on both sides moves away by the width of a wing. All 0 without one.
    ivec4 spread;
    ivec4 pointer;       // left, top, right, bottom: where the game has its mouse pointer, when that is shown elsewhere
    ivec4 pointer_by;    // how far from there; third: whether the view fills the window
    ivec4 bar;           // left, top, width, height: in the window when the view fills it, otherwise in the picture
};
const int scenery = 1, front = 2, film = 4, icons = 8, behind_team = 16, front_team = 32, film_team = 64;

layout(binding = 1) uniform sampler2D source; // alpha: whether the game drew something here
layout(binding = 2) uniform sampler2D in_front; // where "front" shows, and Layers::shift
layout(binding = 5) uniform sampler2D large;
layout(binding = 6) uniform sampler2D art[3]; // behind, front, film
layout(binding = 7) uniform sampler2D team_art[3];
layout(binding = 8) uniform sampler2D icon_art; // light times cover, cover, how much of the lit icon shows
layout(binding = 9) uniform sampler2D panel_art;
layout(binding = 10) uniform sampler2D sprite_art; // large letters and buttons: colours times cover, cover
layout(binding = 11) uniform sampler2D view_art;
layout(binding = 12) uniform sampler2D view_shows; // where the game has nothing in front of it
layout(binding = 13) uniform sampler2D bar_art; // the bar on the view, or the button beside it
layout(location = 0) out vec4 result;

const vec2 game = vec2(640, 480);
const float art_wing = 108, icon_left = 470, icon_scale = 3, sprite_scale = 4;

vec3 enlarged(ivec2 at) { return texelFetch(large, clamp(at, ivec2(0), textureSize(large, 0) - 1), 0).rgb; }

// Sharpens as much as the pixels around allow without leaving their range.
vec3 sharpened(ivec2 at) {
    const vec3 a = enlarged(at - ivec2(0, 1)), b = enlarged(at - ivec2(1, 0)), c = enlarged(at), d = enlarged(at + ivec2(1, 0)), e = enlarged(at + ivec2(0, 1));
    const vec3 lowest = min(min(a, b), min(d, e)), highest = max(max(a, b), max(d, e));
    const vec3 room = min(min(lowest, c) / (4 * highest + 1e-5), (1 - max(highest, c)) / (4 - 4 * lowest + 1e-5));
    const float amount = -clamp(min(room.r, min(room.g, room.b)), 0, 0.1875) * 0.9;
    return clamp(((a + b + d + e) * amount + c) / (4 * amount + 1), 0, 1);
}

// The colour at a place, when "size" pixels of the texture make up one of the
// window: the same weights as taps() in scenery.cpp.
vec4 scaled(sampler2D image, vec2 at, vec2 size) {
    const ivec2 count = textureSize(image, 0);
    if (max(size.x, size.y) <= 1) return textureLod(image, at / vec2(count), 0);
    const vec2 reach = clamp(size, 1, 4), centre = at - 0.5;
    const ivec2 first = ivec2(ceil(centre - reach)), last = ivec2(floor(centre + reach));
    vec4 sum = vec4(0);
    float weights = 0;
    for (int y = first.y; y <= last.y; ++y) {
        for (int x = first.x; x <= last.x; ++x) {
            const vec2 far = max(1 - abs(vec2(x, y) - centre) / reach, 0);
            sum += texelFetch(image, clamp(ivec2(x, y), ivec2(0), count - 1), 0) * (far.x * far.y);
            weights += far.x * far.y;
        }
    }
    return sum / weights;
}

// One of the pictures, "at" from 0 to 1. "size" is that of a pixel of the window,
// "shift" how much darker the team's colours are.
vec3 colour_of(sampler2D image, sampler2D image_team, int has_team, vec2 at, vec2 size, float shift) {
    const vec2 count = vec2(textureSize(image, 0));
    const vec3 colour = scaled(image, at * count, size * count).rgb * brightness;
    if ((shows & has_team) == 0) return colour;
    const vec2 mask = scaled(image_team, at * count, size * count).rg;
    return mix(colour, team[int(clamp(mask.g * 255 + shift, 0, 255) + 0.5)].rgb, mask.r);
}

// Without what the game drew when "bare".
vec3 with_scenery(vec2 at, bool bare) {
    const vec2 whole = vec2(picture.zw);
    const float visible = bare ? 0 : textureLod(source, at / whole, 0).a;
    const vec3 drawn = sharpened(ivec2(at));
    if (visible >= 254 / 255.0) return drawn;
    const vec2 unit = game / vec2(picture.z - 2 * wing, picture.w); // pixels of the game for one of the window
    const vec2 place = (at - vec2(wing, 0)) * unit;
    const vec2 art_size = game + vec2(2 * art_wing, 0), art_at = (place + vec2(art_wing, 0)) / art_size;
    const vec2 column = at * vec2(game.x + 2 * wing_units, game.y) / whole - vec2(wing_units, 0);
    const bool in_game = column.x >= 0.5 && column.x < game.x + 0.5;
    const vec2 maps = textureLod(in_front, column / game, 0).rg;
    vec3 colour;
    if ((shows & film) != 0 && all(greaterThanEqual(place, vec2(film_box.xy))) && all(lessThan(place, vec2(film_box.zw)))) {
        const vec2 size = vec2(film_box.zw - film_box.xy);
        colour = colour_of(art[2], team_art[2], film_team, (place - vec2(film_box.xy)) / size, unit / size, 0);
    } else {
        colour = colour_of(art[0], team_art[0], behind_team, art_at, unit / art_size, in_game ? maps.g * 255 - 128 : 0);
    }
    if ((shows & front) != 0 && in_game && maps.r > 0) {
        colour = mix(colour, colour_of(art[1], team_art[1], front_team, art_at, unit / art_size, 0), maps.r);
    }
    if ((shows & icons) != 0) {
        const vec2 count = vec2(textureSize(icon_art, 0)), size = icon_scale * unit.xx;
        const vec2 icon_at = vec2(count.x - (whole.x - at.x) * size.x, at.y * size.x);
        if (icon_at.x >= 0 && icon_at.y < count.y) {
            const vec3 icon = scaled(icon_art, icon_at, size).rgb;
            const ivec2 spot = ivec2(floor(icon_at / icon_scale + vec2(icon_left, 0)));
            bool on = false;
            for (int i = 0; i < 8; ++i)
                if ((lit >> i & 1) != 0 && all(greaterThanEqual(spot, icon_boxes[i].xy)) && all(lessThan(spot, icon_boxes[i].zw))) on = true;
            if (on) colour = mix(colour, drawn, icon.b);
            else colour = colour * (1 - icon.g) + icon.r * brightness;
        }
    }
    return mix(colour, drawn, visible);
}

// The colour with the large letters and buttons in front, as in SpriteLayer::blend.
vec3 with_sprites(vec3 behind, vec2 at) {
    const vec2 unit = game / vec2(picture.z - 2 * wing, picture.w);
    const vec4 front = scaled(sprite_art, ((at - vec2(wing, 0)) * unit + vec2(art_wing, 0)) * sprite_scale, unit * sprite_scale);
    return behind * (1 - front.a) + front.rgb;
}

// How little the game has in front of its view at a place of the picture.
float view_free(vec2 at) {
    const vec2 pixel = vec2(picture.z - 2 * wing, picture.w) / game;
    if (spread.y != 0) at.x = clamp(at.x, spread.x + pixel.x * 0.5 + 1, spread.y - pixel.x * 0.5 - 1); // a wide view goes on there
    return textureLod(view_shows, (at - vec2(wing, 0)) / (pixel * game), 0).r;
}

void main() {
    const ivec2 here = ivec2(gl_FragCoord.xy);
    const ivec2 on_panel = here - panel.xy;
    if (all(greaterThanEqual(on_panel, ivec2(0))) && all(lessThan(on_panel, panel.zw))) {
        result = vec4(texelFetch(panel_art, on_panel, 0).rgb, 1);
        return;
    }
    if (pointer_by.z != 0) {
        vec3 colour = texelFetch(view_art, clamp(here, ivec2(0), textureSize(view_art, 0) - 1), 0).rgb;
        const ivec2 on_bar = here - bar.xy;
        if (all(greaterThanEqual(on_bar, ivec2(0))) && all(lessThan(on_bar, bar.zw))) {
            const vec4 own = texelFetch(bar_art, on_bar, 0);
            colour = mix(colour, own.rgb, own.a);
        }
        result = vec4(colour * light, 1);
        return;
    }
    const ivec2 place_there = here - picture.xy;
    ivec2 at = place_there;
    if (any(lessThan(at, ivec2(0))) || any(greaterThanEqual(at, picture.zw))) {
        result = vec4(0, 0, 0, 1);
        return;
    }
    bool between = false; // the old edge of the view and the new one
    if (at.y >= spread.z && at.y < spread.w) {
        if (at.x < spread.x - wing) at.x += wing;
        else if (at.x < spread.x) at.x = spread.x, between = true;
        else if (at.x >= spread.y + wing) at.x -= wing;
        else if (at.x >= spread.y) at.x = spread.y - 1, between = true;
    }
    const vec2 centre = vec2(at) + 0.5, share = centre / vec2(picture.zw);
    vec3 colour;
    if (filter_kind == 1) colour = textureLod(source, share, 0).rgb;
    else if (filter_kind == 2) colour = texelFetch(source, ivec2(share * vec2(textureSize(source, 0))), 0).rgb;
    else if ((shows & scenery) != 0) colour = with_scenery(centre, between);
    else colour = sharpened(at);
    const ivec2 on_button = at - bar.xy;
    if (all(greaterThanEqual(on_button, ivec2(0))) && all(lessThan(on_button, bar.zw))) {
        const vec4 own = texelFetch(bar_art, on_button, 0);
        const float in_front_of_it = (shows & scenery) != 0 ? textureLod(source, share, 0).a : 0; // the mouse pointer
        colour = mix(colour, own.rgb, own.a * (1 - in_front_of_it));
    }
    const bool moved = all(greaterThanEqual(at, pointer.xy)) && all(lessThan(at, pointer.zw)); // the mouse pointer from here
    const ivec2 in_view = place_there - view.xy;
    if (filter_kind == 0 && all(greaterThanEqual(in_view, ivec2(0))) && all(lessThan(in_view, view.zw))) {
        colour = mix(colour, texelFetch(view_art, in_view, 0).rgb, between || moved ? 1 : view_free(centre));
    }
    if (filter_kind == 0 && sprites != 0 && !between && !moved) colour = with_sprites(colour, centre);
    const ivec2 on_pointer = place_there - pointer_by.xy;
    if (all(greaterThanEqual(on_pointer, pointer.xy)) && all(lessThan(on_pointer, pointer.zw))) {
        const vec2 there = vec2(on_pointer) + 0.5;
        // It is one of the large images, if there are any.
        if (sprites != 0) colour = with_sprites(colour, there);
        else colour = mix(sharpened(on_pointer), colour, view_free(there));
    }
    result = vec4(colour * light, 1);
}
