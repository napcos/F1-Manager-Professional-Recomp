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

// A disc with files in one folder.
std::string disc(const std::map<std::string, std::string>& files, const std::string& folder) {
    constexpr std::size_t sector = 2048;
    std::string bytes(19 * sector, '\0');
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
    record(17 * sector, 18, sector, folder, true);
    auto at = 18 * sector;
    for (const auto& [name, contents] : files) {
        const auto block = bytes.size() / sector;
        at = record(at, block, contents.size(), name + ";1", false);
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
editor::Field& field(std::vector<editor::Group>& groups, const std::string& label) {
    for (auto& group : groups)
        for (auto& each : group.fields)
            if (each.label == label) return each;
    throw std::logic_error("no field " + label);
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

    const auto folder = fs::temp_directory_path() / "f1-editor-test";
    fs::remove_all(folder);
    fs::create_directories(folder);
    for (const char* data : {"DATA97_I", "DATA97_E"}) { // the Italian and the English game
        const auto image = disc(files, data);
        fs::create_directories(folder / data);
        std::ofstream program(folder / data / "game", std::ios::binary);
        program << "program" << image;
        recomp::Attachment::write_tail(program, recomp::Attachment::disc, image.size());
    }
    std::ofstream(folder / "nothing") << "program";
    check(fails([&] { Editor none(folder / "nothing"); }), "a program without the game");
    try {
        for (const char* data : {"DATA97_I", "DATA97_E"}) test_data(folder / data / "game", data);
        test_backgrounds(folder);
        test_pictures();
    } catch (const std::exception& e) {
        check(false, e.what());
    }
    fs::remove_all(folder);
    if (!failures) std::puts("editor: ok");
    return failures;
}
