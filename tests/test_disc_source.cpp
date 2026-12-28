// Reads a tiny CD as an ISO, as a raw BIN, and as BIN and CUE with music, and
// finds out its language.
#include "disc_source.hpp"
#include "edition.hpp"
#include "recomp/attachment.hpp"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
namespace {
constexpr unsigned sector = 2048, sectors = 20;

void check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "Failed: %s\n", what);
    std::exit(1);
}
void write(const fs::path& path, const std::string& bytes) { std::ofstream(path, std::ios::binary) << bytes; }

// An image with one file, F1.TXT, that crosses into a second sector, and small
// ones with these names.
std::string make_iso(const std::vector<std::string>& more = {}) {
    std::string bytes(sectors * sector, 0);
    const auto p = 16 * sector;
    bytes.replace(p, 7, "\x01" "CD001" "\x01");
    bytes[p + 129] = 8;
    const auto record = [&](unsigned at, unsigned block, unsigned size, const std::string& id, bool directory) {
        bytes[at] = static_cast<char>(33 + id.size());
        bytes[at + 2] = static_cast<char>(block);
        bytes[at + 10] = static_cast<char>(size), bytes[at + 11] = static_cast<char>(size >> 8);
        bytes[at + 25] = directory ? 2 : 0;
        bytes[at + 32] = static_cast<char>(id.size());
        bytes.replace(at + 33, id.size(), id);
    };
    record(p + 156, 17, sector, std::string(1, 0), true);
    record(17 * sector, 18, sector + 3, "F1.TXT;1", false);
    unsigned at = 17 * sector + 33 + 8;
    for (const auto& name : more) {
        record(at, 18, 9, name + ";1", false);
        at += 33 + static_cast<unsigned>(name.size()) + 2;
    }
    for (unsigned i = 0; i < sector + 3; ++i) bytes[18 * sector + i] = static_cast<char>(i * 7);
    return bytes;
}

// The same with the marks and checksums that a CD has around each sector.
std::string make_raw(const std::string& iso) {
    std::string out;
    for (unsigned i = 0; i < sectors; ++i) {
        out += std::string(1, 0) + std::string(10, '\xff') + std::string(1, 0) + std::string(3, 0) + '\x01';
        out += iso.substr(i * sector, sector) + std::string(288, 'x');
    }
    return out;
}

void check_data(DiscSource& disc, const std::string& iso) {
    check(disc.image_size() == iso.size(), "size of the image");
    disc.image().clear();
    disc.image().seekg(0);
    std::string all(iso.size(), 0);
    check(disc.image().read(&all[0], static_cast<std::streamsize>(all.size())) && all == iso, "contents of the image");
    const auto file = disc.read("f1.txt");
    check(file.size() == sector + 3 && file[sector + 2] == static_cast<std::uint8_t>((sector + 2) * 7), "a file on the disc");
    check(disc.read("NONE.TXT").empty(), "a file that is not there");
}

std::string audio(const DiscSource::Audio& track) {
    std::ifstream in(track.file, std::ios::binary);
    in.seekg(static_cast<std::streamoff>(track.offset));
    std::string bytes(track.size, 0);
    in.read(&bytes[0], static_cast<std::streamsize>(bytes.size()));
    return bytes;
}

void fails(const fs::path& path, const char* what) {
    try {
        DiscSource disc(path);
    } catch (const std::runtime_error&) {
        return;
    }
    check(false, what);
}

// What the user is told about a disc with these files.
std::string refusal(const fs::path& path, const std::vector<std::string>& files) {
    write(path, make_iso(files));
    DiscSource disc(path);
    try {
        recognize(disc);
    } catch (const std::runtime_error& e) {
        return e.what();
    }
    return {};
}
}

int main() {
    const auto folder = fs::temp_directory_path() / "f1-disc-source-test";
    fs::remove_all(folder);
    fs::create_directories(folder);
    const auto iso = make_iso(), raw = make_raw(iso);
    const std::string second(2352 * 3, 'a'), third(2352 * 5, 'b'), gap(2352 * 2, 'g');

    write(folder / "game.iso", iso);
    {
        DiscSource disc(folder / "game.iso");
        check_data(disc, iso);
        check(disc.audio().empty(), "an ISO has no music");
    }
    // An installed game: something, the image, and the end of an attachment.
    {
        std::ofstream program(folder / "f1", std::ios::binary);
        program << "runtime" << iso;
        recomp::Attachment::write_tail(program, recomp::Attachment::disc, iso.size());
    }
    {
        DiscSource disc(folder / "f1");
        check_data(disc, iso);
        disc.close();
        fs::remove(folder / "f1"); // fails on Windows while it is open
    }
    write(folder / "alone.bin", raw);
    {
        DiscSource disc(folder / "alone.bin");
        check_data(disc, iso);
    }

    // One BIN for all tracks. The second one has a gap in front.
    write(folder / "all.bin", raw + gap + second + third);
    write(folder / "all.cue", "FILE \"C:\\Rips\\ALL.BIN\" BINARY\r\n  TRACK 01 MODE1/2352\r\n    INDEX 01 00:00:00\r\n"
                              "  TRACK 02 AUDIO\r\n    INDEX 00 00:00:20\r\n    INDEX 01 00:00:22\r\n"
                              "  TRACK 03 AUDIO\r\n    INDEX 01 00:00:25\r\n");
    for (const char* name : {"all.cue", "all.bin"}) {
        DiscSource disc(folder / name);
        check_data(disc, iso);
        check(disc.audio().size() == 2 && disc.audio()[1].number == 3, "number of tracks");
        check(audio(disc.audio()[0]) == second && audio(disc.audio()[1]) == third, "sound of the tracks");
    }

    // One BIN for each track, found from the first one. The data has small sectors.
    write(folder / "game (Track 1).bin", iso);
    write(folder / "game (Track 2).bin", gap + second);
    write(folder / "game.cue", "FILE \"game (Track 1).bin\" BINARY\n  TRACK 01 MODE1/2048\n    INDEX 01 00:00:00\n"
                               "FILE \"game (Track 2).bin\" BINARY\n  TRACK 02 AUDIO\n    INDEX 00 00:00:00\n    INDEX 01 00:00:02\n");
    {
        DiscSource disc(folder / "game (Track 1).bin");
        check_data(disc, iso);
        check(disc.audio().size() == 1 && audio(disc.audio()[0]) == second, "a track in its own file");
    }

    write(folder / "missing.cue", "FILE \"nowhere.bin\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n");
    write(folder / "short.cue", "FILE \"alone.bin\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n  TRACK 02 AUDIO\n    INDEX 01 00:01:00\n");
    write(folder / "music.cue", "FILE \"alone.bin\" BINARY\n  TRACK 01 AUDIO\n    INDEX 01 00:00:00\n");
    write(folder / "noise.iso", std::string(100000, 'n'));
    fails(folder / "missing.cue", "a sheet without its file");
    fails(folder / "short.cue", "a file that ends too early");
    fails(folder / "music.cue", "a sheet without data");
    fails(folder / "noise.iso", "a file that is no disc");
    fails(folder / "none.iso", "a missing file");

    const auto language = folder / "language.iso";
    check(refusal(language, {}).find("non è F1 Manager") != std::string::npos, "a disc without the game");
    check(refusal(language, {"F1.EXE", "3D.RSC", "F1_D.RSC"}).find("Lingua") != std::string::npos, "a disc in another language");
    for (const char* file : {"F1_I.RSC", "F1_E.RSC"})
        check(refusal(language, {"F1.EXE", "3D.RSC", file}).find("versione") != std::string::npos, "another version in a known language");
    fs::remove_all(folder);
    std::puts("disc source tests passed");
}
