#pragma once
#include "scene.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

// The whole circuit with its cars, also what the camera does not see. The
// game's 3D library keeps it in memory as a tree of things with their models.
// Rays need it: a tree beside the picture throws a shadow into it, and a car
// reflects what is behind the camera.
struct World {
    enum class Kind : std::uint32_t { plain, plant, car, water, road, glass }; // as in rays.glsl
    struct Triangle { // as in rays.glsl
        float at[3][2];      // in the texture
        float normals[3][3]; // of the corners, smooth where a car is round
        std::uint32_t material; // of those of its model
        float detail;        // how much of the texture there is to a metre
        float unused = 0;
    };
    static_assert(sizeof(Triangle) == 72);
    struct Model {
        std::uint32_t first = 0;               // triangle
        std::uint32_t closed = 0, pierced = 0; // how many of each: first those without holes, then those with empty pixels
    };
    struct Shapes { // the same for as long as the circuit does not change
        std::vector<Model> models;
        std::vector<std::array<float, 3>> places; // three for each triangle, in metres
        std::vector<Triangle> triangles;
    };
    struct Material {
        std::shared_ptr<const SceneTexture> texture; // or null
        std::uint8_t number = 0;                     // of its colour, without a texture
        Kind kind = Kind::plain;
        float at[6] = {1, 0, 0, 1, 0, 0}; // from the triangle's place in the texture to the real one
    };
    struct Thing {
        std::uint32_t model, materials; // the first one of its own
        float place[12];                // three rows of four: from the model to the world
        std::uint32_t id;               // the same in each picture
    };
    std::shared_ptr<const Shapes> shapes;
    std::vector<Material> materials;
    std::vector<Thing> things;
    float camera[12];  // as Thing::place. It looks along -z, and y is up
    float half_height; // of what it shows, one metre away
    float sun[3];      // the way to it
    int weather;       // 1 is clear, 2 has clouds, 3 has rain
};

namespace world {
using FindTexture = std::function<std::shared_ptr<const SceneTexture>(std::uint32_t pixels, std::uint32_t row, std::uint32_t width, std::uint32_t height)>;
// "camera" is the game's thing for the camera in use. Null when there is nothing to see.
std::shared_ptr<const World> read(std::uint32_t camera, int weather, const FindTexture& texture);
}
