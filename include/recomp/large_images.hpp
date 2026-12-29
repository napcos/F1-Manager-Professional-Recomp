#pragma once
#include <cstddef>
#include <cstdint>

namespace recomp {
// Large versions of the small images that the game draws: letters, buttons,
// photos and logos. They are at the end of f1-hd.dat, from
// tools/hd/pack_sprites.py, and in the files of f1-data/immagini, which the
// editor of the launcher writes for pictures that the player chose.
//
// Textures of the 3D view of the track are there too.
//
// Such a part has, with the lowest byte of each number first:
//   u32 number of large images, u32 number of looks
//   for each large image two times u32 offset, u32 size: the colours, and where
//   the team's colour goes (size 0: nowhere); both from the start of the file
//   for each look u64 checksum of the game's image and the 24 bytes of Look
//   ...the images themselves, PNG or JPEG
//   u32 offset of this part, "F1SPRIT1"
struct LargeImages {
    static constexpr int scale = 4; // pixels of the large images for one of the game
    static constexpr char mark[8] = {'F', '1', 'S', 'P', 'R', 'I', 'T', '1'};

    enum Kind : std::uint8_t {
        plain, // has its own colours
        team,  // also has places in the colour of the player's team
        mono,  // has one colour, which the game chooses from its palette
        texture // of the 3D view, "solid" and whole as in 3D.RSC; the second image says how opaque it is
    };
    enum Flags : std::uint8_t {
        pointer = 1, // it is the game's mouse pointer
        own = 2      // the player's, which is shown whatever the palette
    };
    struct Look { // of an image, when the palette has these colours
        std::uint16_t art, frame;
        Kind kind;
        std::uint8_t colour;        // number of the colour, if mono
        std::uint8_t flags;
        std::uint8_t samples;       // how many of the next ones count
        std::uint8_t numbers[4];    // of colours that it has
        std::uint8_t colours[4][3]; // what they are where it looks as intended
    };

    // Of the numbers of colours of an image; "solid" when it is drawn with its places of number 0.
    static std::uint64_t checksum(int width, int height, bool solid, const std::uint8_t* numbers, std::size_t size) {
        std::uint64_t hash = 0xcbf29ce484222325;
        const auto mix = [&hash](std::uint64_t value) { hash = (hash ^ value) * 0x100000001b3; };
        mix(static_cast<std::uint64_t>(width)), mix(static_cast<std::uint64_t>(height)), mix(solid);
        for (std::size_t i = 0; i < size; ++i) mix(numbers[i]);
        return hash;
    }
};
static_assert(sizeof(LargeImages::Look) == 24, "as in the files");
}
