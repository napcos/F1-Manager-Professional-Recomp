#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

// High-definition pictures that take the place of the game's backgrounds, and
// go on to the left and right of them. They come from a file made by
// tools/hd/pack.py. The game keeps drawing its own picture: where that still
// shows the background, pixel for pixel, the large one is used instead, so
// everything the game draws over it stays visible and in its place.
//
// The game gives parts of some backgrounds the colour of the player's team, by
// changing colours 193 to 250 of its palette. The pictures say where those
// parts are and how light they are, and the palette says in which colour. A
// picture may also have such parts where the game has none, such as the car in
// the pits: they get the colour that the game used last.
//
// On the car with the sponsors the game paints the livery and the places for
// stickers in the team's colours too. There the large picture stays and only
// becomes as much lighter or darker as the game made its own.
//
// Where the game plays a film in front of a background, the file has a large
// picture for each of its frames, found in the same way.
//
// Some screens have eight small icons at the top right. They move to the corner
// of the wide picture, and with them the mouse: see spot().
class Scenery {
public:
    static constexpr int cell = 8; // the size of the squares in "busy"
    static constexpr int game_width = 640, game_height = 480, wing = 108; // wing: what a picture adds on each side

    struct Box {
        int left, top, right, bottom; // the last two are not included
        bool has(int x, int y) const { return x >= left && x < right && y >= top && y < bottom; }
    };

    // Throws std::runtime_error when the file cannot be used. "own" is a folder
    // with pictures of the player, see recomp/backgrounds.hpp.
    explicit Scenery(const std::filesystem::path& file, const std::filesystem::path& own = {});
    ~Scenery();

    // Where a picture is shown: the size of the game's part of it, and how much
    // of each wing. All in pixels of the finished picture.
    struct Place {
        int width = 0, height = 0, wing = 0;
        int wing_units() const { return width ? (wing * game_width + width / 2) / width : 0; } // in pixels of the game
        bool operator==(const Place& o) const { return width == o.width && height == o.height && wing == o.wing; }
    };
    // Where the game thinks the mouse pointer is, and how far from there it is shown.
    struct Pointer {
        int x = -100, y = -100, right = 0, down = 0;
    };
    // Calls the function with each number below the count, possibly at the same time.
    using Share = std::function<void(int count, const std::function<void(int)>& work)>;
    struct Rows {
        int first, last; // last is not included
    };

    // Looks which background the game shows: 640x480 numbers of colours, top
    // row first, and 256 colours of three values up to 63. When it is a known
    // one, "layer" becomes what the game drew over it: rows of
    // 640 + 2 * wing_units pixels, blue, green, red, bottom row first. Returns
    // the rows of the game, from the top, for which "blend" changed. "busy"
    // has 1 for squares with something else in them that the picture lacks.
    Rows look(const std::uint8_t* pixels, const std::uint8_t* palette, const Pointer& pointer, const Place& place, const Share& share,
              std::vector<std::uint8_t>& layer, const std::vector<std::uint8_t>* busy = nullptr);
    bool found() const { return current_ >= 0; }

    // Puts the background around and behind row y, from the top, of the enlarged layer.
    void blend(std::uint32_t* row, int y) const;

    // For drawing with the graphics card, which scales and blends by itself.
    // After leave_unscaled, "look" keeps the pictures as they are in the file,
    // "blend" must not be used, and layers() says what to draw.
    struct Art {
        int width = 0, height = 0;
        std::vector<std::uint8_t> colours; // red, green, blue and an unused one. Whoever has made a copy may empty these two
        std::vector<std::uint8_t> team;    // where the team's colour goes and how dark it is there, or empty
    };
    struct Layers {
        std::shared_ptr<Art> behind, front, film; // front and film can be null
        Box film_box;                             // in pixels of the game
        const std::uint8_t *visible, *in_front;   // 255 where the layer of "look" shows, and, without the wings, where "front" does
        const std::uint8_t* shift;                // how much darker the team's colours of "behind" are, from no_shift, or null
        bool icons;                               // whether there are any
        unsigned lit;                             // a bit for each of them
        int brightness;                           // 256 for that of the pictures
        const std::array<std::array<int, 3>, 256>* team; // its colours
    };
    static constexpr int no_shift = 128;
    void leave_unscaled() { unscaled_ = true; }
    Layers layers() const; // when found(); valid until the next look
    // What the icons look like: rows of three values, see scale_icons. They
    // show the top right part of the game's picture, icon_scale times as large.
    static constexpr int icon_count = 8, icon_left = 470, icon_height = 126, icon_scale = 3;
    const std::vector<std::uint8_t>& icons() const { return icons_; }
    static const Box& icon_box(int number);
    static Box pointer_box(int x, int y); // what the game's mouse pointer covers when it is there

    // For a mouse at this place of the picture, in pixels of the game (left of
    // 0 and right of 639 on the wings): what to tell the game. The game cannot
    // draw its pointer on the wings, so there it gets a place where nothing
    // else is, and buttons must not reach it.
    struct Spot {
        Pointer pointer;
        bool buttons = true;
    };
    Spot spot(int x, int y);

private:
    struct Part { // of the file
        std::uint32_t offset, size;
    };
    struct Source { // where a picture is
        Part art, team;
        std::filesystem::path own; // instead of "art", unless it is empty
    };
    struct Files;
    struct Picture;
    struct Film;
    struct Scaled;
    struct Counted { // 1 for each pixel of a picture that says something, 0 for places the game fills
        int number = -1;
        std::vector<std::uint8_t> pixels;
    };
    void remember(Counted& counted, int number) const;
    std::array<int, 2> find(const std::uint8_t* pixels) const;
    bool light(const Picture& picture, const std::uint8_t* pixels, const std::uint8_t* palette, bool behind);
    void compare(const Picture& picture, const std::uint8_t* pixels, const Pointer& pointer, const Share& share);
    int find_frame(Film& film, const Picture& picture, const std::uint8_t* pixels) const;
    void show_film(const std::uint8_t* pixels, const Share& share);
    void arrange(const std::uint8_t* pixels, const std::uint8_t* palette, const Pointer& pointer, bool icons, std::vector<std::uint8_t>& layer);
    std::shared_ptr<Scaled> scale(int number, const Place& place, const Share& share) const;
    std::shared_ptr<Scaled> scale(const Source& source, int number, const Box& part, const Place& place, const Share& share) const;
    std::shared_ptr<Scaled> read(const Source& source, int number, const Box& part) const;
    Files decode(const Source& source, int channels, const Share& share) const;
    void scale_icons();

    bool unscaled_ = false;
    std::filesystem::path file_;
    std::vector<Picture> pictures_;
    std::vector<Film> films_;
    std::vector<std::uint8_t> icons_; // see scale_icons
    std::vector<std::shared_ptr<Scaled>> recent_; // the last one used first
    int current_ = -1, over_ = -1;                // the background, and what is in front of it
    std::shared_ptr<Scaled> art_, over_art_;
    Place place_;
    int film_ = -1, frame_ = 0;                  // what plays in front of the background
    std::shared_ptr<Scaled> frame_art_;
    int brightness_ = 0;                         // 256 for that of the picture
    std::array<std::array<int, 3>, 256> team_{}; // from light to dark
    std::array<std::array<int, 3>, 256> last_team_{}; // the same as the game last gave it, at full brightness
    Counted counted_, over_counted_;             // of current_ and over_
    std::vector<std::uint8_t> drawn_;            // whether the game drew something here, for each of its pixels
    std::vector<std::uint8_t> in_front_;         // 255 where over_ shows
    std::vector<std::uint8_t> shift_;            // see Layers
    std::vector<std::uint8_t> visible_;          // the same for the layer
    std::array<bool, icon_count> on_{};          // icons the game has lit
    struct {
        int left = 0, width = 0, height = 0;
        std::vector<std::uint8_t> light, cover, lit, number;
    } icon_art_;

    // For spot(), which another thread calls.
    std::mutex mutex_;
    std::vector<std::uint8_t> busy_; // squares of the game's picture with something in them; empty without a background
    bool has_icons_ = false;
    int wing_units_ = 0;
    Pointer parked_, rest_; // rest_: where the picture says that nothing is
};
