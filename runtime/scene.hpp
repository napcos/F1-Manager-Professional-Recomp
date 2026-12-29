#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

class Files;

// The 3D view of the track. The game draws it with a 3D library, triangle by
// triangle, at 480x293 pixels or less and with textures of half their size.
// The runtime writes the triangles down on their way, so that Gpu can draw them
// again as large as the window, with the full textures or high-definition ones.
//
// The game still makes its own small view. Where the finished picture shows
// that, pixel for pixel, the large one takes its place, so whatever else the
// game draws in front of it stays visible.
struct SceneTexture {
    int width = 0, height = 0;
    std::vector<std::uint8_t> numbers; // of colours, top row first; 0 is empty
    std::uint64_t checksum = 0;        // see recomp::LargeImages::checksum, "solid"
    // In bad weather the game gives each colour of a texture the number of a
    // darker one. This is then the texture as it was, and what became of its numbers.
    std::shared_ptr<const SceneTexture> brighter;
    std::array<std::uint8_t, 256> darker{};
};

struct World;

struct Scene {
    struct Corner {
        float x, y;  // in the view, in pixels of the game
        float w;     // how far away
        float u, v;  // 1 is the whole texture, which repeats itself. In triangles without one, u is the number of their colour
        float light; // row of "shades", or -1 for the colours as they are
    };
    struct Run { // of triangles that look alike
        std::shared_ptr<const SceneTexture> texture; // or null
        std::uint32_t first, count;                  // corners
    };
    int width = 0, height = 0;
    float aspect = 0; // width by height of what it shows. Different from that of its pixels while the view is widened
    std::vector<Corner> corners;
    std::vector<Run> runs;
    std::vector<std::uint8_t> shades;  // rows of 256 numbers of colours: each colour in this light
    std::vector<std::uint8_t> numbers; // the game's own view
    // The sky is a picture behind all that. "sky_x" and "sky_y" say which of its pixels is at the top left.
    std::shared_ptr<const SceneTexture> sky; // or null
    int sky_x = 0, sky_y = 0;
    std::shared_ptr<const World> world; // everything there is, when rays need it, or null
    std::uint8_t below_sky = 0; // the number of the colour under that picture
};

struct ShownScene {
    std::shared_ptr<const Scene> scene; // null when there is none in the picture
    int left = 0, top = 0;              // in the picture
    float same = 0;                     // how much of it nothing is in front of, up to 1
};

namespace scene {
// From now on the triangles are written down. Must come after game::load and
// before snapshot::start.
void start(Files& files);
// Before the game changes what the monitor shows: its view may be ready. Also
// makes the game draw what is far away.
void finish();
unsigned drawn(); // how many pictures the game has begun to draw
// The game's camera is to see this much from now on, width by height, or as
// much as usual with 0. The game's own view gets narrow then, as its size
// stays the same.
void widen(float aspect);
// Whether views from now on come with the whole world, for rays.
void with_world(bool wanted);
// The camera sees as much as usual until the next view: for saving the game.
void narrow();
// The game has just turned to a camera, see corrections.sci.
constexpr std::uint32_t camera_call = 0x10B;
void camera_chosen();
// Whether a picture of 640x480 numbers of colours shows one of the last views.
ShownScene find(const std::uint8_t* numbers);
// For each pixel of such a picture 255 where it shows this one. Any thread may ask.
std::vector<std::uint8_t> visible(const ShownScene& shown, const std::uint8_t* numbers);
}
