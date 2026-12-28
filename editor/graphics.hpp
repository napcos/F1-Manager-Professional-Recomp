#pragma once
#include "game_files.hpp"
#include "picture.hpp"

#include <cstdint>
#include <vector>

namespace editor {
// The pictures of people, teams, engines and sponsors. The game has each of
// them several times, for screens with other sizes and palettes; a new one
// goes to all these places. They are in two files: USER_I.RSC, which the
// game's own editor changes too, and F1_I.RSC.
class Graphics {
public:
    static constexpr int drivers = 59, engineers = 76, teams = 19, engines = 10, sponsors = 85, team_colours = 16;

    explicit Graphics(GameFiles& files);

    Picture driver(int number) const;
    Picture engineer(int number) const;
    Picture logo(int team) const;
    Picture engine(int number) const;
    void set_driver(int number, const Picture& picture);
    void set_engineer(int number, const Picture& picture);
    void set_logo(int team, const Picture& picture);
    void set_engine(int number, const Picture& picture);
    void restore_driver(int number);
    void restore_engineer(int number);
    void restore_logo(int team);
    void restore_engine(int number);

    // SPONSOR.DAT says where the pictures of a sponsor are: "offsets" are the
    // 60 of its record. Those on the car, its driver and the helmet are drawn
    // from different angles. New ones of these go to the end of F1_I.RSC,
    // because they may need more room.
    static constexpr int sponsor_offsets = 60;
    using Offsets = std::vector<std::uint32_t>;
    Picture sponsor(const Offsets& offsets) const;
    void set_sponsor(Offsets& offsets, const Picture& picture);
    // What the stickers on the car look like, for the tests.
    Picture sticker(const Offsets& offsets, int number) const;

    // The colour of a team, 1 to 16, and where TEAMS.DAT has it from.
    std::array<std::uint8_t, 3> team_colour(int number) const;
    static std::uint32_t team_colour_offset(const GameFiles& files, int number);

    void save(); // what changed
private:
    struct Layout { // where things are in F1_I.RSC, which depends on the edition of the game
        std::uint32_t size, first_engine, first_team_colour;
        std::uint32_t office, contract, sketch, garage, talk, start, car, film; // palettes
    };
    static const Layout& layout(const GameFiles& files);
    std::uint32_t engine_pixels(int number) const;

    struct Image { // of a file
        int width = 0, height = 0;
        std::vector<std::uint32_t> frames; // where the pixels start
    };
    // One of the places of a picture in USER_I.RSC.
    struct Place {
        int image, frame;
        const Palette* palette;
        double light = 1; // compared to the picture
    };
    using Places = std::vector<Place>;

    GameFiles& files_;
    Bytes user_, user_original_, main_;
    bool user_changed_ = false, main_changed_ = false;
    std::vector<Image> images_; // of USER_I.RSC
    // Of the screens that show these pictures.
    Palette office_, contract_, sketch_, garage_, talk_, start_, car_, film_;
    Offsets all_sponsors_; // of the disc, one sponsor after the other
    Colours sticker_colours_{};

    const Image& image(int number) const { return images_[static_cast<std::size_t>(number)]; }
    Places driver_places(int number) const;
    Places engineer_places(int number) const;
    Places logo_places(int team) const;        // only the logo
    Places framed_logo_places(int team) const; // with something around it
    Picture show(const Place& place) const;
    Colours colours_of(const Place& place) const;
    void put(const Place& place, const Picture& picture, const Colours& usable);
    void put(const Place& place, const std::vector<std::uint8_t>& numbers);
    void restore(const Places& places);
    std::vector<std::uint8_t> frame_around_logo(std::size_t which) const; // of framed_logo_places
};
}
