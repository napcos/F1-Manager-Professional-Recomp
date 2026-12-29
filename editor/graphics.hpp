#pragma once
#include "game_files.hpp"
#include "large_pictures.hpp"
#include "picture.hpp"

#include <cstdint>
#include <vector>

namespace editor {
// The pictures of people, teams, engines and sponsors. The game has each of
// them several times, for screens with other sizes and palettes; a new one
// goes to all these places. They are in two files: USER_I.RSC, which the
// game's own editor changes too, and F1_I.RSC. Both have small pictures with
// few colours, so each new one is also kept as a large picture, which the game
// shows instead, and so does the editor.
class Graphics {
public:
    static constexpr int drivers = 59, engineers = 76, teams = 19, engines = 10, engine_logos = 8, sponsors = 85, team_colours = 16;

    explicit Graphics(GameFiles& files);

    Picture driver(int number) const;
    Picture engineer(int number) const;
    Picture logo(int team) const;
    Picture engine(int number) const;
    // Some engines have the same logo.
    static int logo_of_engine(int engine);
    Picture engine_logo(int logo) const;
    void set_driver(int number, const Picture& picture);
    void set_engineer(int number, const Picture& picture);
    void set_logo(int team, const Picture& picture);
    void set_engine(int number, const Picture& picture);
    void set_engine_logo(int logo, const Picture& picture);
    void restore_driver(int number);
    void restore_engineer(int number);
    void restore_logo(int team);
    void restore_engine(int number);
    void restore_engine_logo(int logo);
    void restore_sponsor(int number);

    // SPONSOR.DAT says where the pictures of a sponsor are: "offsets" are the
    // 60 of its record. Those on the car, its driver and the helmet are drawn
    // from different angles. New ones of these go to the end of F1_I.RSC,
    // because they may need more room.
    static constexpr int sponsor_offsets = 60;
    using Offsets = std::vector<std::uint32_t>;
    Picture sponsor(int number, const Offsets& offsets) const;
    void set_sponsor(int number, Offsets& offsets, const Picture& picture);
    // Another one for the wide places on the car, its driver and the helmet.
    Picture wide_sponsor(int number, const Offsets& offsets) const;
    void set_wide_sponsor(int number, Offsets& offsets, const Picture& picture);
    // What the stickers on the car look like, for the tests.
    Picture sticker(const Offsets& offsets, int number) const;

    // The colour of a team, 1 to 16, and where TEAMS.DAT has it from.
    std::array<std::uint8_t, 3> team_colour(int number) const;
    static std::uint32_t team_colour_offset(const GameFiles& files, int number);

    void save(); // what changed
private:
    struct Layout { // where things are in F1_I.RSC, which depends on the edition of the game
        std::uint32_t size, first_engine, first_team_colour;
        std::uint32_t engine_sheets[3], logo_sheets[2]; // smaller pictures of the engines, and their logos
        std::uint32_t office, contract, sketch, garage, talk, start, car, film; // palettes
    };
    static const Layout& layout(const GameFiles& files);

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
    // A picture in F1_I.RSC.
    struct MainPlace {
        std::uint32_t start, size; // of its bytes
        int width, height;
        const Palette* palette;
        bool packed;
    };
    using MainPlaces = std::vector<MainPlace>;
    using Entries = std::vector<LargePictures::Entry>;

    GameFiles& files_;
    Bytes user_, user_original_, main_;
    bool user_changed_ = false, main_changed_ = false;
    LargePictures large_;
    std::vector<Image> images_; // of USER_I.RSC
    // Of the screens that show these pictures.
    Palette office_, contract_, sketch_, garage_, talk_, start_, car_, film_;
    Offsets all_sponsors_; // of the disc, one sponsor after the other
    Colours sticker_colours_{};
    // For each sticker, the places that any sponsor of the disc uses.
    std::array<std::vector<bool>, sponsor_offsets> sticker_rooms_;

    const Image& image(int number) const { return images_[static_cast<std::size_t>(number)]; }
    Places driver_places(int number) const;
    Places engineer_places(int number) const;
    Places logo_places(int team) const;        // only the logo
    Places framed_logo_places(int team) const; // with something around it
    Picture show(const Place& place) const;
    // The large picture that the owner has there, or else the game's.
    Picture show(const std::string& owner, const Place& place) const;
    Colours colours_of(const Place& place) const;
    // Also adds the large picture.
    void put(const Place& place, const Picture& picture, const Colours& usable, Entries& large);
    void put(const Place& place, const std::vector<std::uint8_t>& numbers);
    void restore(const Places& places);
    MainPlace main_place(std::uint32_t image, int frame, const Palette& palette) const;
    MainPlaces engine_places(int number) const;
    MainPlaces engine_logo_places(int logo) const;
    std::vector<std::uint8_t> numbers_at(const MainPlace& place) const; // 0: nothing, if packed
    void restore(const MainPlaces& places);
    static std::string sponsor_owner(int number);
    static std::string wide_sponsor_owner(int number);
    void add_stickers(Offsets& offsets, const Picture& logo, bool square_ones, bool wide_ones, Entries& large);
    std::vector<std::uint8_t> frame_around_logo(std::size_t which) const; // of framed_logo_places
};
}
