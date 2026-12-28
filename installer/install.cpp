#include "install.hpp"

#include "convert.hpp"
#include "payload.hpp"
#include "recomp/attachment.hpp"
#include "tools.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <random>
#include <stdexcept>

namespace fs = std::filesystem;
namespace {
// The game was sold as a separate disc for each language. They differ in F1.EXE,
// so each has hints of its own, and share 3D.RSC.
struct Edition {
    const char* program_hash;
    const char* hints; // folder in "hints"
};
constexpr Edition editions[] = {{"7fa367e78a3ed20ddbb4aecf52e1b88bfa7422e178b7274ea076e1039507be25", "f1"},           // Italian
                                {"30e5ae68e4a0592f709a4a9b918d2d2315a05ad663494ceedb3c43aa66891ccb", "f1-english"}}; // English
constexpr char resources_hash[] = "1cfb0bebf34e4a8ace34515cca78b081a6aee714afb4b3e2f729b065dd7e8d95";
constexpr char backgrounds_name[] = "f1-hd.dat";

struct Game {
    recomp::Bytes program, resources;
    const Edition* edition;
};

Game read_game(DiscSource& disc) {
    Game game{disc.read("F1.EXE"), disc.read("3D.RSC"), nullptr};
    if (game.program.empty() || game.resources.empty()) throw std::runtime_error("Questo disco non è F1 Manager Professional");
    const auto hash = recomp::sha256(game.program);
    for (const auto& edition : editions)
        if (hash == edition.program_hash) game.edition = &edition;
    if (!game.edition || recomp::sha256(game.resources) != resources_hash)
        throw std::runtime_error("Questa versione di F1 Manager Professional non è supportata");
    return game;
}

[[noreturn]] void disk_full() { throw std::runtime_error("Non riesco a scrivere: il disco è pieno o la cartella non è scrivibile"); }

// A folder of its own under the system's temporary one, removed at the end.
class WorkFolder {
public:
    WorkFolder() {
        std::random_device random;
        for (int attempt = 0; attempt < 100; ++attempt) {
            path = fs::temp_directory_path() / ("f1-launcher-" + std::to_string(random()));
            if (!fs::create_directory(path)) continue;
            fs::permissions(path, fs::perms::owner_all);
            return;
        }
        throw std::runtime_error("Non riesco a creare una cartella temporanea");
    }
    ~WorkFolder() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
    WorkFolder(const WorkFolder&) = delete;
    WorkFolder& operator=(const WorkFolder&) = delete;
    fs::path path;
};

// A file that only gets its name once it is complete.
class NewFile {
public:
    explicit NewFile(const fs::path& path) : path_(path), unfinished_(path) {
        unfinished_ += ".new";
        out.open(unfinished_, std::ios::binary);
        if (!out) disk_full();
    }
    ~NewFile() {
        if (finished_) return;
        out.close();
        std::error_code ignored;
        fs::remove(unfinished_, ignored);
    }
    NewFile(const NewFile&) = delete;
    NewFile& operator=(const NewFile&) = delete;
    void write(const void* data, std::uint64_t size) {
        if (!out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size))) disk_full();
    }
    void copy(std::istream& in, std::uint64_t size, const std::function<void(std::uint64_t)>& copied, const std::atomic<bool>& cancel) {
        std::vector<char> buffer(1 << 20);
        for (std::uint64_t done = 0; done < size;) {
            if (cancel) throw tools::Cancelled();
            const auto part = std::min<std::uint64_t>(buffer.size(), size - done);
            if (!in.read(buffer.data(), static_cast<std::streamsize>(part))) throw std::runtime_error("Non riesco a leggere tutto il file del disco");
            write(buffer.data(), part);
            copied(done += part);
        }
    }
    void finish(bool program = false) {
        out.close();
        if (!out) disk_full();
        if (program) fs::permissions(unfinished_, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec | fs::perms::others_read | fs::perms::others_exec);
        std::error_code error;
        fs::rename(unfinished_, path_, error);
        if (error) throw std::runtime_error("Non riesco a sostituire " + path_.filename().u8string() + ". Il gioco è ancora aperto?");
        finished_ = true;
    }
    std::ofstream out;

private:
    fs::path path_, unfinished_;
    bool finished_ = false;
};

void write_music(DiscSource& disc, const fs::path& folder, const std::function<void(install::Progress)>& report, const std::atomic<bool>& cancel) {
    fs::create_directories(folder);
    std::uint64_t all = 0, before = 0;
    for (const auto& track : disc.audio()) all += track.size;
    for (const auto& track : disc.audio()) {
        const auto number = std::to_string(track.number);
        NewFile file(folder / ("track" + std::string(number.size() < 2 ? "0" : "") + number + ".wav"));
        const auto put = [&](std::uint64_t value, int size) {
            for (int i = 0; i < size; ++i) file.out.put(static_cast<char>(value >> 8 * i));
        };
        file.out << "RIFF", put(track.size + 36, 4), file.out << "WAVEfmt ";
        put(16, 4), put(1, 2), put(2, 2), put(44100, 4), put(44100 * 4, 4), put(4, 2), put(16, 2);
        file.out << "data", put(track.size, 4);
        std::ifstream in(track.file, std::ios::binary);
        in.seekg(static_cast<std::streamoff>(track.offset));
        file.copy(in, track.size, [&](std::uint64_t done) { report({install::Step::music, static_cast<float>(before + done) / static_cast<float>(all)}); }, cancel);
        file.finish();
        before += track.size;
    }
}
}

void install::check_disc(DiscSource& disc) { read_game(disc); }

void install::check_backgrounds(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    char start[5];
    if (!in.read(start, sizeof start) || std::memcmp(start, "F1MHD", sizeof start) != 0) throw std::runtime_error("Questo non è un file f1-hd.dat");
}

void install::write_program(DiscSource& disc, const std::uint8_t* runtime, std::uint64_t runtime_size, const fs::path& to,
                            const std::function<void(Progress)>& report, const std::atomic<bool>& cancel) {
    using recomp::Attachment;
    report({Step::check, -1});
    const auto source = read_game(disc);
    report({Step::convert, -1});
    std::vector<std::uint8_t> game;
    {
        const WorkFolder work;
        game = convert_game(source.program, source.resources, payload::hints(source.edition->hints), payload::hints("drivers"), payload::includes(), work.path, cancel).write();
    }
    report({Step::write, 0});
    NewFile file(to);
    file.write(runtime, runtime_size);
    file.write(game.data(), game.size());
    Attachment::write_tail(file.out, Attachment::game, game.size());
    const auto size = disc.image_size();
    disc.image().clear();
    disc.image().seekg(0);
    file.copy(disc.image(), size, [&](std::uint64_t done) { report({Step::write, static_cast<float>(done) / static_cast<float>(size)}); }, cancel);
    Attachment::write_tail(file.out, Attachment::disc, size);
    file.finish(true);
}

fs::path install::run(const Request& request, const std::function<void(Progress)>& report, const std::atomic<bool>& cancel) {
    DiscSource disc(request.disc);
    if (!request.backgrounds.empty()) check_backgrounds(request.backgrounds);
    std::error_code error;
    fs::create_directories(request.folder, error);
    if (!fs::is_directory(request.folder, error)) throw std::runtime_error("Non riesco a creare la cartella di installazione");

    const auto backgrounds = request.folder / backgrounds_name;
    // Choosing the file that is already installed is fine.
    const bool copy_backgrounds = !request.backgrounds.empty() && !fs::equivalent(request.backgrounds, backgrounds, error);
    std::uint64_t needed = disc.image_size() + (64u << 20); // the program is far smaller than that
    for (const auto& track : disc.audio()) needed += track.size;
    if (copy_backgrounds) needed += fs::file_size(request.backgrounds);
    const auto space = fs::space(request.folder, error);
    if (!error && space.available < needed)
        throw std::runtime_error("Nella cartella di installazione servono " + std::to_string((needed >> 20) + 1) + " MB liberi, ce ne sono " +
                                 std::to_string(space.available >> 20));

    const auto program = request.folder / program_name;
    write_program(disc, request.runtime, request.runtime_size, program, report, cancel);
    if (!disc.audio().empty()) write_music(disc, request.folder / "music", report, cancel);
    if (copy_backgrounds) {
        const auto size = fs::file_size(request.backgrounds);
        std::ifstream in(request.backgrounds, std::ios::binary);
        NewFile file(backgrounds);
        file.copy(in, size, [&](std::uint64_t done) { report({Step::backgrounds, static_cast<float>(done) / static_cast<float>(size)}); }, cancel);
        file.finish();
    }
    return program;
}
