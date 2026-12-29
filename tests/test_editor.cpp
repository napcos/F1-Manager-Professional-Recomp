// Changes a tiny installed game, with made up people and teams, and checks
// what is in its files then.
#include "editor.hpp"

#include "recomp/attachment.hpp"
#include "recomp/language.hpp"

#include <cstdio>
#include <cstring>
#include <map>
#include <stdexcept>

namespace fs = std::filesystem;
using editor::Editor;
namespace {
void word(std::string& bytes, std::size_t at, int value) {
    for (std::size_t i = 0; i < 4; ++i) bytes[at + i] = static_cast<char>(value >> 8 * i);
}
int word(const editor::Bytes& bytes, std::size_t at) { return bytes[at] | bytes[at + 1] << 8 | bytes[at + 2] << 16 | bytes[at + 3] << 24; }

// A disc with files in one folder, next to it those whose names begin with a slash, and the past seasons in theirs.
std::string disc(const std::map<std::string, std::string>& files, const std::string& folder) {
    constexpr std::size_t sector = 2048;
    std::string bytes(20 * sector, '\0');
    bytes.replace(16 * sector, 7, "\x01" "CD001" "\x01");
    bytes[16 * sector + 129] = 8;
    const auto record = [&](std::size_t at, std::size_t block, std::size_t size, const std::string& name, bool folder) {
        const auto length = 34 + name.size() / 2 * 2;
        bytes[at] = static_cast<char>(length);
        word(bytes, at + 2, static_cast<int>(block));
        word(bytes, at + 10, static_cast<int>(size));
        bytes[at + 25] = folder ? 2 : 0;
        bytes[at + 32] = static_cast<char>(name.size());
        bytes.replace(at + 33, name.size(), name);
        return at + length;
    };
    record(16 * sector + 156, 17, sector, std::string(1, '\0'), true);
    auto top = record(17 * sector, 18, sector, folder, true);
    top = record(top, 19, sector, "SAVE", true);
    auto at = 18 * sector;
    const std::string seasons = "SAVE/";
    for (const auto& [name, contents] : files) {
        const auto block = bytes.size() / sector;
        if (name[0] == '/') top = record(top, block, contents.size(), name.substr(1) + ";1", false);
        else if (name.rfind(seasons, 0) == 0) record(19 * sector, block, contents.size(), name.substr(seasons.size()) + ";1", false);
        else at = record(at, block, contents.size(), name + ";1", false);
        bytes += contents;
        bytes.resize((bytes.size() + sector - 1) / sector * sector);
    }
    return bytes;
}

int failures = 0;
void check(bool good, const char* what) {
    if (!good) std::printf("wrong: %s\n", what), ++failures;
}
template <class Action> bool fails(const Action& action) {
    try {
        action();
    } catch (const std::runtime_error&) {
        return true;
    }
    return false;
}

editor::Picture plain(int width, int height, int red, int green, int blue) {
    editor::Picture picture(width, height);
    for (std::size_t i = 0; i < picture.pixels.size(); i += 4) {
        picture.pixels[i] = static_cast<std::uint8_t>(red), picture.pixels[i + 1] = static_cast<std::uint8_t>(green);
        picture.pixels[i + 2] = static_cast<std::uint8_t>(blue), picture.pixels[i + 3] = 255;
    }
    return picture;
}
editor::Field& field(std::vector<editor::Field>& fields, const std::string& label) {
    for (auto& each : fields)
        if (each.label == label) return each;
    throw std::runtime_error("no field " + label);
}
editor::Field& field(std::vector<editor::Group>& groups, const std::string& label) {
    for (auto& group : groups)
        for (auto& each : group.fields)
            if (each.label == label) return each;
    throw std::runtime_error("no field " + label);
}

void test_data(const fs::path& program, const std::string& folder) {
    const auto data = program.parent_path() / "f1-data" / folder;
    Editor game(program);
    check(game.count(Editor::drivers) == 59 && game.name(Editor::drivers, 2) == "Pilota Tre2" && !game.changed(), "names");

    auto pilot = game.groups(Editor::drivers, 0);
    field(pilot, "Nome").set_text("Niccolò d'Aragò€");
    field(pilot, "Talento").set_number(150);
    field(pilot, "Nazionalità").set_number(8);
    check(field(pilot, "Nome").text() == "Niccolò d'Aragò", "a name with accents, without what the game lacks");
    check(field(pilot, "Talento").number() == 100, "the highest number");
    field(pilot, "Nome").set_text("   ");
    check(field(pilot, "Nome").text() == "Niccolò d'Aragò", "no empty name");
    check(!fs::exists(data), "nothing written before saving");
    game.save();
    const auto drivers = editor::read_file(data / "FAHRER.DAT");
    check(!std::strcmp(reinterpret_cast<const char*>(&drivers[0]), "Niccol\x95 d'Arag\x95") && !std::strcmp(reinterpret_cast<const char*>(&drivers[0x28]), "D'ARAG\xe3"), "a name in the file");
    check(word(drivers, 0xa8) == 100 && word(drivers, 0x6c) == 8, "numbers in the file");
    check(!fs::exists(data / "TEAMS.DAT"), "only what changed is written");

    // Team 1 has drivers 1 and 2, team 2 has 3 and 4. Driver 50 is free.
    auto team = game.groups(Editor::teams, 0), other = game.groups(Editor::teams, 1);
    field(team, "Primo pilota").set_number(4);
    check(field(team, "Primo pilota").number() == 4 && field(other, "Secondo pilota").number() == 1, "drivers change places");
    pilot = game.groups(Editor::drivers, 0);
    check(field(pilot, "Squadra").text() == "Squadra 2", "the driver's team");
    field(team, "Secondo pilota").set_number(50);
    pilot = game.groups(Editor::drivers, 1);
    check(field(pilot, "Squadra").text() == "Libero", "a driver without a team");
    field(team, "Primo pilota").set_number(50);
    check(field(team, "Primo pilota").number() == 50 && field(team, "Secondo pilota").number() == 4, "drivers of one team change places");

    // Engineers 1 and 6 have the same job, in teams 1 and 2.
    field(team, "Progettista capo").set_number(6);
    check(field(team, "Progettista capo").number() == 6 && field(other, "Progettista capo").number() == 1, "engineers change places");

    field(team, "Fabbrica").set_number(3);
    field(team, "Progettazione").set_number(0);
    check(field(team, "Fabbrica").number() == 3 && field(team, "Progettazione").number() == 0 && field(team, "Rampa e gara").number() == 1, "buildings");
    field(team, "Nome").set_text("Rossa");
    game.restore(Editor::teams, 0);
    check(game.name(Editor::teams, 0) == "Squadra 1" && field(team, "Primo pilota").number() == 50, "a restored team keeps its drivers");

    auto motor = game.groups(Editor::engines, 3);
    field(motor, "Velocità massima").set_number(330);
    field(motor, "Velocità massima").set_number(360);
    game.save();
    const auto engines = editor::read_file(data / "MOTOREN.DAT");
    check(word(engines, 3 * 3324 + 0x70 + 21 * 4) == 360 && word(engines, 3 * 3324 + 0x70 + 800 * 3 + 10 * 4) == 240 && word(engines, 3 * 3324 + 0xcec) == 960, "the speeds of an engine");

    auto track = game.groups(Editor::circuits, 5);
    field(track, "Riga 2").set_text(std::string(80, 'x'));
    check(field(track, "Riga 2").text().size() == 59 && field(track, "Riga 3").text().empty(), "a text that is too long");
    game.discard();
    check(field(track, "Riga 2").text().empty() && !game.changed(), "discarding");

    recomp::language = recomp::Language::english;
    pilot = game.groups(Editor::drivers, 0);
    check(field(pilot, "Nationality").options[7].second == "Italy" && game.title(Editor::engines) == std::string("Engines"), "English");
    recomp::language = recomp::Language::italian;

    // The colours are at other places in the graphics of the English game.
    team = game.groups(Editor::teams, 0);
    field(team, "Colore").set_number(3);
    check(field(team, "Colore").number() == 3, "a colour");
    game.save();
    check(word(editor::read_file(data / "TEAMS.DAT"), 0xdc) == (folder == "DATA97_I" ? 10363058 : 10260143) + 2 * 1544, "a colour in the file");

    game.restore_all();
    check(!fs::exists(data / "FAHRER.DAT") && game.name(Editor::drivers, 0) == "Pilota Uno0", "restoring all");

    editor::write_file(data / "FAHRER.DAT", {1, 2, 3});
    check(fails([&] { Editor broken(program); }), "a broken file");
    fs::remove(data / "FAHRER.DAT");
}

// 3D.RSC with the liveries, each in one colour with a hole, and a car of one triangle.
std::string track_file() {
    constexpr std::size_t side = 512;
    const auto part = [](int kind, const std::string& contents) {
        std::string out;
        for (const int value : {kind, static_cast<int>(contents.size())})
            for (int shift = 24; shift >= 0; shift -= 8) out += static_cast<char>(value >> shift);
        return out + contents;
    };
    std::vector<std::pair<std::string, std::string>> files;
    const char* teams[] = {"BENE", "WILL", "FERR", "MCLA", "JORD", "SAUB", "LIGI", "TYRR", "ARRO", "MINA", "STEW", "LOLA"};
    for (int i = 0; i < 28; ++i) {
        std::string pixels(8 + side * side, static_cast<char>(1 + i % 3));
        for (std::size_t y = 0; y < side; ++y)
            for (std::size_t x = 0; x < side / 4; ++x) pixels[8 + y * side + x] = 0;
        files.emplace_back(i < 12 ? std::string("CAR_") + teams[i] + ".8" : (i < 21 ? "TC0" : "TC") + std::to_string(i - 11) + ".8", std::string(16, '\0') + part(3, "\3") + part(33, pixels));
    }
    const auto reals = [](std::initializer_list<int> values, int each) {
        std::string out{0, 0, 0, static_cast<char>(static_cast<int>(values.size()) / each)};
        for (const int value : values) out += value == 0 ? std::string(4, '\0') : value == 1 ? std::string("\x3f\x80\0\0", 4) : std::string("\xbf\x80\0\0", 4);
        return out;
    };
    files.emplace_back("MONACO.MOD", "something Wagen01-fill" + std::string(1, '\0') + part(23, reals({-1, -1, 0, 1, -1, 0, 0, 1, 0}, 3)) + part(24, reals({0, 0, 0, 0, 0, 0}, 2)) +
                                         part(53, std::string("\0\0\0\1\0\0\0\1\0\2\0\0\0", 13)));
    std::string out(8 + files.size() * 24, '\0');
    word(out, 0, static_cast<int>(files.size()));
    for (std::size_t i = 0; i < files.size(); ++i) {
        word(out, 8 + i * 24, static_cast<int>(out.size())), word(out, 12 + i * 24, static_cast<int>(files[i].second.size()));
        out.replace(18 + i * 24, files[i].first.size(), files[i].first);
        out += files[i].second;
    }
    return out;
}
// With the colours 1 red, 2 green and 3 blue on the track.
std::string colour_file(std::size_t at) {
    std::string out(at + 768, '\0');
    for (std::size_t i = 0; i < 3; ++i) out[at + 3 + i * 4] = 63;
    return out;
}

// Two seasons, with races, drivers and teams as made in main().
void test_seasons(const fs::path& program) {
    const auto file = program.parent_path() / "f1-data" / "STORICO" / "HISTORY.DAT";
    Editor game(program);
    const auto group = [&](int season) { return game.groups(Editor::seasons, season); };
    const auto choose = [&](const char* what, int number) {
        auto all = group(1);
        field(all, what).set_number(number);
    };
    check(game.count(Editor::seasons) == 3 && game.name(Editor::seasons, 1) == "Stagione 1996", "seasons");
    auto last = group(1);
    check(field(last, "Anno di partenza delle nuove partite").text() == "1997" && last.size() == 6, "the first year of the game");
    field(last, "Anno di partenza delle nuove partite").set_text("2026");
    check(game.name(Editor::seasons, 0) == "Stagione 2024" && game.name(Editor::seasons, 1) == "Stagione 2025", "the seasons before another year");
    field(last, "Anno di partenza delle nuove partite").set_text("12");
    check(game.name(Editor::seasons, 1) == "Stagione 1949", "the lowest year");
    field(last, "Anno di partenza delle nuove partite").set_text("2026");

    // Groups 3, 4 and 5 are results, points of drivers and points of teams; their races begin at field 4.
    check(last[3].fields.size() == 4 + 2 && last[3].fields[4].label == "Italia", "a field for each race");
    last[3].fields[4].set_number(1), last[3].fields[5].set_number(2);
    check(last[4].fields[4].number() == 10 && field(last[4].fields, "Totale").text() == "16", "points of a driver");
    check(last[5].fields[4].number() == 10 && field(last[5].fields, "Totale").text() == "16", "points of the driver's team");
    choose("Pilota", 1);
    last = group(1);
    last[3].fields[4].set_number(3);
    check(field(last[5].fields, "Totale").text() == "20" && field(last, "Campione piloti").text() == "Pilota Uno, 16 punti", "both drivers of a team");
    last[3].fields[4].set_number(101); // broken down
    check(last[3].fields[4].number() == 101 && last[4].fields[4].number() == 0 && field(last[5].fields, "Totale").text() == "16", "a driver who retired");
    last[4].fields[5].set_number(5);
    check(field(last[4].fields, "Totale").text() == "5" && field(last[5].fields, "Totale").text() == "21", "points of one's own");
    field(last, "Numero di piloti").set_number(4);
    field(last, "Numero di gare").set_number(40);
    last = group(1);
    check(last[3].fields[0].options.size() == 4 && last[3].fields[0].options[3].second == "4. Pilota 4", "a new driver has a name");
    check(last[3].fields.size() == 4 + 17 && last[3].fields[6].label == "Gara 3", "no more races than the game has room for");
    check(!fs::exists(file), "nothing written before saving");
    game.save();

    const auto seasons = editor::read_file(file);
    constexpr std::size_t record = 0x3348, driver = record + 0xc44 + 0x120;
    check(seasons.size() == 2 * record && word(seasons, 0) == 2024 && word(seasons, record) == 2025 && word(seasons, record + 4) == 17 && word(seasons, record + 0xc40) == 4, "seasons in the file");
    check(word(seasons, driver + 0x90 + 4) == -1 && word(seasons, driver + 0xd8 + 4) == 2000 && word(seasons, driver + 0x44) == 5, "a result in the file");

    // Points of a race, after the seasons.
    const auto points_file = file.parent_path() / "PUNTI.DAT";
    auto points = game.groups(Editor::seasons, 2);
    check(!fs::exists(points_file) && field(points, "Sistema").number() == 2 && field(points, "1° posto").number() == 10 && field(points, "7° posto").number() == 0, "the game's own points");
    field(points, "Sistema").set_number(4);
    check(field(points, "1° posto").number() == 25 && field(points, "10° posto").number() == 1, "points since 2010");
    field(points, "10° posto").set_number(500);
    check(field(points, "10° posto").number() == 99 && field(points, "Sistema").number() == 0, "points of one's own");
    choose("Pilota", 0);
    last = group(1);
    last[3].fields[4].set_number(2);
    check(last[4].fields[4].number() == 18, "a result with other points");
    game.save();
    const auto saved = editor::read_file(points_file);
    check(saved.size() == 40 && word(saved, 0) == 25 && word(saved, 36) == 99, "points in the file");
    Editor reopened(program);
    auto again = reopened.groups(Editor::seasons, 2);
    check(field(again, "10° posto").number() == 99, "points read again");
    game.restore(Editor::seasons, 2);
    check(field(points, "1° posto").number() == 10 && field(points, "10° posto").number() == 0, "the original points again");
    game.restore(Editor::seasons, 1);
    last = group(1);
    check(game.name(Editor::seasons, 1) == "Stagione 2025" && last[3].fields.size() == 4 + 2 && field(last[5].fields, "Totale").text() == "0", "a restored season keeps its year");
}

void test_liveries(const fs::path& program) {
    const auto data = program.parent_path() / "f1-data";
    const auto file = program.parent_path() / "livery.png";
    Editor game(program);
    check(game.count(Editor::cars) == 28 && game.name(Editor::cars, 1) == "Squadra 2" && game.name(Editor::cars, 12) == "Altre: Giallo", "the names of liveries");
    auto image = game.images(Editor::cars, 1).at(0);
    auto seen = image.show();
    check(seen.width == 512 && seen.at(10, 10)[1] == 255 && seen.at(10, 10)[3] == 255 && seen.at(500, 10)[3] == 0, "a livery, the right way round");
    // From above and from the side, where the triangle is only a line.
    auto car = game.liveries().car(plain(64, 64, 9, 8, 7), 0, 0, 60, 40);
    check(car.at(30, 24)[0] == 9 && car.at(30, 24)[3] == 255 && car.at(2, 2)[3] == 0, "the car");
    car = game.liveries().car(plain(64, 64, 9, 8, 7), 1.5707963, 0, 60, 40);
    check(car.at(20, 24)[3] == 0, "the car from the side");

    auto drawn = plain(2048, 2048, 0, 0, 255);
    for (int y = 0; y < 2048; ++y)
        for (int x = 0; x < 512; ++x) drawn.at(x, y)[0] = 255, drawn.at(x, y)[2] = 0;
    editor::write_file(file, encode_png(drawn));
    image.replace(file);
    check(game.changed() && !fs::exists(data / "3D.RSC"), "a livery is not written before saving");
    game.save();
    seen = Editor(program).images(Editor::cars, 1).at(0).show();
    check(seen.width == 2048 && seen.at(10, 10)[0] == 255 && seen.at(1000, 10)[2] == 255 && seen.at(2000, 10)[3] == 0, "the large livery");
    fs::remove_all(data / "immagini");
    seen = Editor(program).images(Editor::cars, 1).at(0).show();
    check(seen.width == 512 && seen.at(3, 3)[0] == 255 && seen.at(300, 3)[2] == 255 && seen.at(500, 3)[3] == 0, "the livery in the game's file");
    check(Editor(program).images(Editor::cars, 2).at(0).show().at(3, 3)[2] == 255, "the others stay");
    editor::write_file(file, encode_png(plain(200, 100, 1, 2, 3)));
    check(fails([&] { image.replace(file); }), "a livery that is not square");
    game.restore(Editor::cars, 1);
    game.save();
    check(!fs::exists(data / "3D.RSC") && image.show().at(3, 3)[1] == 255, "the original livery");
}

void test_backgrounds(const fs::path& folder) {
    // One background with the team's colour on its right half.
    const auto art = encode_png(plain(107, 60, 200, 100, 50));
    auto mask = plain(214, 60, 0, 0, 0);
    for (int y = 0; y < 60; ++y)
        for (int x = 50; x < 107; ++x)
            for (int c = 0; c < 3; ++c) mask.at(x, y)[c] = 255;
    const auto team = encode_png(mask);
    std::string file = "F1MHD002";
    const auto add = [&file](std::size_t value) { file.append(4, '\0'), word(file, file.size() - 4, static_cast<int>(value)); };
    add(1), add(0), add(0);
    const std::size_t head = 8 + 12 + 16 + 28 + 1024 + 640 * 480 + 4;
    add(head), add(art.size()), add(head + art.size()), add(team.size());
    file.append(28 + 1024, '\0');
    file.append(640 * 480, '\7');
    add(0);
    file.append(art.begin(), art.end());
    file.append(team.begin(), team.end());
    editor::write_file(folder / "f1-hd.dat", editor::Bytes(file.begin(), file.end()));

    editor::Backgrounds scenes(folder / "f1-hd.dat", folder / "sfondi");
    check(scenes.count() == 1 && scenes.has_team(0) && !scenes.changed(0) && !scenes.has_film(0), "the backgrounds");
    if (scenes.count() != 1) return;
    editor::write_file(folder / "new.png", encode_png(plain(300, 60, 1, 2, 3)));
    scenes.replace(0, folder / "new.png");
    auto seen = scenes.picture(0);
    check(scenes.changed(0) && !scenes.keeps_team(0) && !scenes.can_keep_team(0) && seen.width == 107 && seen.at(50, 30)[2] == 3, "another background");
    // A copy of the original that only differs where the team's colour is not.
    auto copy = plain(107, 60, 200, 100, 50);
    for (int y = 0; y < 60; ++y)
        for (int x = 0; x < 40; ++x) copy.at(x, y)[0] = 0;
    editor::write_file(folder / "new.png", encode_png(copy));
    scenes.replace(0, folder / "new.png");
    check(scenes.can_keep_team(0) && scenes.keeps_team(0), "a changed copy keeps the team's colour");
    scenes.keep_team(0, false);
    check(scenes.changed(0) && !scenes.keeps_team(0), "not keeping it");
    check(fails([&] { scenes.replace(0, folder / "f1-hd.dat"); }) && scenes.changed(0), "a file that is no picture");
    scenes.restore(0);
    check(!scenes.changed(0) && scenes.picture(0).at(5, 5)[0] == 200, "the original background");
    check(editor::Backgrounds(folder / "none.dat", folder).count() == 0, "no backgrounds");
}

void test_background_of_logos() {
    using namespace editor;
    Picture logo(40, 30);
    std::fill(logo.pixels.begin(), logo.pixels.end(), std::uint8_t{255});
    const auto paint = [&](int left, int top, int right, int bottom, int red, int others) {
        for (int y = top; y < bottom; ++y)
            for (int x = left; x < right; ++x) logo.at(x, y)[0] = static_cast<std::uint8_t>(red), logo.at(x, y)[1] = logo.at(x, y)[2] = static_cast<std::uint8_t>(others);
    };
    check(without_background(logo).pixels == logo.pixels, "a white picture stays");
    paint(9, 9, 31, 21, 255, 128); // half red, as at the edge of what is drawn
    paint(10, 10, 30, 20, 255, 0);
    paint(15, 13, 20, 17, 255, 255);
    const auto seen = without_background(logo);
    check(seen.at(2, 2)[3] == 0 && seen.at(12, 12)[3] == 255, "white around a logo is left out");
    check(seen.at(17, 15)[3] == 255, "white inside a logo stays");
    check(seen.at(9, 14)[3] > 120 && seen.at(9, 14)[3] < 135 && seen.at(9, 14)[1] < 5, "no white rim");
    paint(1, 1, 6, 7, 0, 0), paint(3, 3, 4, 5, 255, 255), paint(5, 5, 6, 7, 255, 255), paint(1, 1, 2, 2, 255, 255); // like a letter
    check(without_background(logo).at(3, 3)[3] == 0, "holes of letters are empty");
    paint(1, 1, 6, 7, 255, 255);
    for (int y = 0; y < 30; ++y)
        for (int x = 0; x < 40; ++x)
            if (logo.at(x, y)[1] == 255 && (x / 4 + y / 4) % 2 && (x < 9 || x > 30 || y < 9 || y > 20)) std::fill_n(logo.at(x, y), 3, std::uint8_t{204});
    check(without_background(logo).at(5, 1)[3] == 0 && without_background(logo).at(1, 1)[3] == 0, "grey squares too");
    logo.at(0, 0)[3] = 0;
    check(without_background(logo).pixels == logo.pixels, "a picture with empty places stays");
    paint(0, 0, 40, 30, 200, 20);
    logo.at(0, 0)[3] = 255;
    check(without_background(logo).pixels == logo.pixels, "a coloured one too");
}

void test_pictures() {
    auto picture = plain(40, 20, 255, 0, 0);
    for (int y = 0; y < 20; ++y) picture.at(0, y)[3] = 0;
    const auto again = editor::decode_picture(encode_png(picture));
    check(again.width == 40 && again.height == 20 && again.pixels == picture.pixels, "a PNG file");
    check(trimmed(picture).width == 39, "without empty edges");
    check(cropped(picture, 1).width == 20 && cropped(picture, 4).height == 10, "cropping");
    check(resized(picture, 10, 5).at(5, 2)[0] == 255 && flattened(picture).at(0, 0)[1] == 255, "resizing");
    editor::Palette palette{};
    editor::Colours usable{};
    palette[3] = {255, 0, 0}, palette[4] = {250, 0, 0}, palette[5] = {0, 0, 255};
    usable[4] = usable[5] = true;
    check(to_palette(plain(4, 4, 255, 0, 0), palette, usable) == std::vector<std::uint8_t>(16, 4), "only the usable colours");
}
}

int main() {
    // As small as the editor accepts.
    std::map<std::string, std::string> files{{"FAHRER.DAT", std::string(59 * 568, '\0')}, {"INGS.DAT", std::string(76 * 148, '\0')},
                                             {"TEAMS.DAT", std::string(19 * 1212, '\0')}, {"MOTOREN.DAT", std::string(10 * 3324, '\0')},
                                             {"SPONSOR.DAT", std::string(85 * 432, '\0')}, {"STRINFO.DAT", std::string(17 * 508, '\0')}};
    const char* numbers[] = {"Uno", "Due", "Tre"};
    for (std::size_t i = 0; i < 59; ++i) {
        const auto name = std::string("Pilota ") + numbers[i % 3] + std::to_string(i);
        files["FAHRER.DAT"].replace(i * 568, name.size(), name);
        word(files["FAHRER.DAT"], i * 568 + 0x5c, i < 38 ? static_cast<int>(i / 2 + 1) : 0);
    }
    for (std::size_t i = 0; i < 19; ++i) {
        auto& teams = files["TEAMS.DAT"];
        const auto name = "Squadra " + std::to_string(i + 1);
        teams.replace(i * 1212 + 4, name.size(), name);
        for (int k = 0; k < 2; ++k) word(teams, i * 1212 + 0x48 + static_cast<std::size_t>(k) * 4, static_cast<int>(i) * 2 + 1 + k);
        for (std::size_t k = 0; k < 5; ++k) word(teams, i * 1212 + 0x174 + k * 20, static_cast<int>(k + 1));
    }
    for (std::size_t i = 0; i < 76; ++i) {
        word(files["INGS.DAT"], i * 148 + 0x44, static_cast<int>(i / 5 + 1));
        word(files["INGS.DAT"], i * 148 + 0x7c, static_cast<int>(i % 5 + 1));
    }
    for (std::size_t i = 0; i < 10; ++i) {
        for (std::size_t list = 0; list < 4; ++list)
            for (std::size_t k = 0; k < 22; ++k) word(files["MOTOREN.DAT"], i * 3324 + 0x70 + list * 800 + k * 4, k == 21 ? 300 : static_cast<int>(k) * 20);
        word(files["MOTOREN.DAT"], i * 3324 + 0xcec, 800);
    }
    auto& seasons = files["SAVE/HISTORY.DAT"];
    seasons.assign(2 * 0x3348, '\0');
    const auto write = [&](std::size_t at, const std::string& text) { seasons.replace(at, text.size(), text); };
    for (std::size_t i = 0; i < 2; ++i) { // two races, and one team with two drivers
        const auto season = i * 0x3348;
        word(seasons, season, 1995 + static_cast<int>(i));
        for (const std::size_t count : {0x4, 0xc40}) word(seasons, season + count, 2);
        word(seasons, season + 0x2e04, 1);
        write(season + 8 + 4, "Italia"), write(season + 8 + 0xb8 + 4, "Monaco");
        for (std::size_t k = 0; k < 2; ++k) {
            const auto driver = season + 0xc44 + k * 0x120;
            write(driver, std::string("Pilota ") + numbers[k]), write(driver + 0x3c, "SQU");
        }
        write(season + 0x2e08, "Squadra");
    }

    const auto folder = fs::temp_directory_path() / "f1-editor-test";
    fs::remove_all(folder);
    fs::create_directories(folder);
    for (const char* data : {"DATA97_I", "DATA97_E"}) { // the Italian and the English game
        files["/3D.RSC"] = track_file();
        files["/F1_I.RSC"] = colour_file(10348394), files["/F1_E.RSC"] = colour_file(10245479);
        const auto image = disc(files, data);
        fs::create_directories(folder / data);
        std::ofstream program(folder / data / "game", std::ios::binary);
        program << "program" << image;
        recomp::Attachment::write_tail(program, recomp::Attachment::disc, image.size());
    }
    std::ofstream(folder / "nothing") << "program";
    check(fails([&] { Editor none(folder / "nothing"); }), "a program without the game");
    try {
        for (const char* data : {"DATA97_I", "DATA97_E"}) test_data(folder / data / "game", data), test_seasons(folder / data / "game"), test_liveries(folder / data / "game");
        test_backgrounds(folder);
        test_pictures(), test_background_of_logos();
    } catch (const std::exception& e) {
        check(false, e.what());
    }
    fs::remove_all(folder);
    if (!failures) std::puts("editor: ok");
    return failures;
}
