#pragma once
#include "backgrounds.hpp"
#include "game_files.hpp"
#include "graphics.hpp"
#include "liveries.hpp"
#include "recomp/history.hpp"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace editor {
// What can be changed in an installed game, as lists of fields and pictures
// that a window can show without knowing them. Texts are in the
// language of the program (see recomp/language.hpp).
//
// The game reads all this when a new game starts, so saved games keep what
// they had. Nothing is written before save(), except for the backgrounds.
struct Field {
    enum class Kind { text, number, bar, choice };
    std::string label;
    Kind kind;
    // Texts of texts and numbers
    int most = 0; // characters, or the highest number
    int least = 0;
    std::string unit{};
    bool digits = false; // a text that only has these
    std::vector<std::pair<int, std::string>> options{}; // of a choice: the value and how it is called
    std::function<std::string()> text{};
    std::function<void(const std::string&)> set_text{};
    std::function<int()> number{}; // of all but texts
    std::function<void(int)> set_number{};
    std::function<std::array<std::uint8_t, 3>(int)> colour{}; // of a choice between colours
    std::string note{};                                       // where to change what cannot be changed here
};
struct Group {
    std::string name;
    std::vector<Field> fields;
    // Two columns, one with long texts, or four for the races of a season, below two rows of two.
    enum class Shape { columns, lines, table, races } shape = Shape::columns;
    std::vector<std::string> across{}, down{};                         // of a table
};
// The picture of an entry.
struct Image {
    std::string name; // empty when there is only one
    std::string change, hint; // what the button says, and which picture fits
    std::function<Picture()> show;
    std::function<void(const std::filesystem::path&)> replace;
    std::function<void(const std::filesystem::path&)> export_to;
    const char* export_extension;
};

class Editor {
public:
    enum Section { drivers, engineers, teams, engines, sponsors, circuits, seasons, cars, backgrounds };
    static constexpr int sections = 9;

    // Throws a message for the user when there is no game that it knows.
    explicit Editor(const std::filesystem::path& program);

    static const char* title(Section section);
    int count(Section section) const;
    std::string name(Section section, int number) const;
    std::vector<Group> groups(Section section, int number);
    std::vector<Image> images(Section section, int number);
    Backgrounds& scenes() { return *backgrounds_; }
    Liveries& liveries();

    bool changed() const { return changed_; }
    void save();
    void discard();                            // everything since the last save
    void restore(Section section, int number); // to what is on the disc
    void restore_all();                        // at once, with the backgrounds

private:
    struct Table {
        const char* file;
        int size, count;
        Bytes contents, original;
        bool changed = false;
    };
    GameFiles files_;
    std::unique_ptr<Graphics> graphics_; // null until needed: they are large
    std::unique_ptr<Liveries> liveries_; // the same
    std::unique_ptr<Backgrounds> backgrounds_;
    std::array<Table, 7> tables_; // in the order of the sections
    bool changed_ = false;
    std::array<int, recomp::Points::places> points_{}; // of a race, which is an entry of the seasons
    bool points_changed_ = false;
    int race_ = 0, season_driver_ = 0, season_team_ = 0; // of a season, whose fields are shown

    void load();
    Graphics& graphics();
    void touch(Section section);
    int get(Section section, int number, int offset) const;
    void set(Section section, int number, int offset, int value);
    std::string text(Section section, int number, int offset, int room) const;
    void set_text(Section section, int number, int offset, int room, const std::string& value);
    static int get(const Table& table, int number, int offset, const Bytes& contents);

    Field number_field(const char* label, Section section, int number, int offset, int least, int most, const char* unit = "");
    Field bar_field(const char* label, Section section, int number, int offset);
    Field text_field(const char* label, Section section, int number, int offset, int room, int most, bool digits = false);
    Field choice_field(const char* label, Section section, int number, int offset, const std::vector<std::string>& names);
    Field name_field(Section section, int number); // of a person
    std::vector<std::pair<int, std::string>> people(Section section, int job) const;

    void sign_driver(int team, int seat, int driver);
    int engineer_of(int team, int job) const;
    void sign_engineer(int team, int job, int engineer);
    int buildings(int team, int kind) const;
    void set_buildings(int team, int kind, int count);
    int top_speed(int engine) const;
    void set_top_speed(int engine, int speed);

    // Points of a race, for each place
    Group points_group();
    void set_points(const std::vector<int>& points);

    // Seasons before the first one of the game
    std::vector<Group> season_groups(int season);
    int start_year() const;
    void set_start_year(int year);
    std::string race_name(int season, int race) const;
    // A race's points, race -1 being the sum of all, which follows.
    int driver_points(int season, int driver, int race) const;
    void set_driver_points(int season, int driver, int race, int points);
    int team_points(int season, int team, int race) const;
    void set_team_points(int season, int team, int race, int points);
    int result(int season, int driver, int race) const;
    void set_result(int season, int driver, int race, int result);
    int team_of_driver(int season, int driver) const; // -1: not known
    std::string best(int season, bool teams) const;
    void set_season_count(int season, int offset, int count);

    Graphics::Offsets sponsor_offsets(int sponsor) const;
    void set_sponsor_offsets(int sponsor, const Graphics::Offsets& offsets);
};
}
