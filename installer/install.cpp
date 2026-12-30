#include "install.hpp"

#include "convert.hpp"
#include "edition.hpp"
#include "new_file.hpp"
#include "payload.hpp"
#include "recomp/attachment.hpp"
#include "recomp/language.hpp"
#include "recomp/le.hpp"
#include "tools.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <random>
#include <stdexcept>

namespace fs = std::filesystem;
using recomp::tr;
namespace {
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
        throw std::runtime_error(tr("Non riesco a creare una cartella temporanea", "Cannot create a temporary folder"));
    }
    ~WorkFolder() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
    WorkFolder(const WorkFolder&) = delete;
    WorkFolder& operator=(const WorkFolder&) = delete;
    fs::path path;
};

// What a file is, without reading all of it. Empty when there is none.
std::string description(const fs::path& file) {
    std::error_code error;
    const auto path = fs::weakly_canonical(file, error);
    if (error || !fs::is_regular_file(path, error)) return {};
    const auto size = fs::file_size(path, error);
    const auto time = fs::last_write_time(path, error).time_since_epoch().count();
    return std::to_string(size) + " " + std::to_string(time) + " " + path.u8string();
}

struct Record {
    std::string installer, disc, backgrounds, films;
};
Record read_record(const fs::path& folder) {
    std::ifstream in(folder / install::record_name, std::ios::binary);
    Record record;
    std::getline(in, record.installer);
    std::getline(in, record.disc);
    std::getline(in, record.backgrounds);
    std::getline(in, record.films); // missing in older ones
    return record;
}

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

bool install::is_current(const fs::path& folder, const fs::path& disc, const fs::path& backgrounds, const fs::path& films) {
    std::error_code error;
    if (!fs::is_regular_file(folder / program_name, error)) return false;
    const auto record = read_record(folder);
    const auto same = [&](const fs::path& file, const std::string& used) { return file.empty() || (!used.empty() && description(file) == used); };
    return same(disc, record.disc) && same(backgrounds, record.backgrounds) && (backgrounds.empty() || fs::is_regular_file(folder / backgrounds_name, error)) &&
           same(films, record.films) && (films.empty() || fs::is_regular_file(folder / films_name, error)) &&
           record.installer == recomp::sha256(recomp::read_file(tools::own_program()));
}

void install::check_backgrounds(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    char start[5];
    if (!in.read(start, sizeof start) || std::memcmp(start, "F1MHD", sizeof start) != 0) throw std::runtime_error(tr("Questo non è un file f1-hd.dat", "This is not an f1-hd.dat file"));
}

bool install::are_films(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    char start[8];
    return in.read(start, sizeof start) && std::memcmp(start, "F1FILM01", sizeof start) == 0;
}

void install::check_films(const fs::path& file) {
    if (!are_films(file)) throw std::runtime_error(tr("Questo non è un file f1-film.dat", "This is not an f1-film.dat file"));
}

bool install::write_program(DiscSource& disc, const std::uint8_t* runtime, std::uint64_t runtime_size, const fs::path& to,
                            const std::function<void(Progress)>& report, const std::atomic<bool>& cancel) {
    using recomp::Attachment;
    report({Step::check, -1});
    const auto source = recognize(disc);
    report({Step::convert, -1});
    std::vector<std::uint8_t> game;
    bool keeps_saves;
    {
        const WorkFolder work;
        const auto image = convert_game(source.program, source.resources, payload::hints(hints_of(source.edition)), payload::hints("drivers"), payload::includes(), work.path, cancel);
        keeps_saves = keeps_saved_games(source.edition, image);
        game = image.write();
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
    disc.close(); // it may be the file that is replaced now
    file.finish(true);
    return keeps_saves;
}

fs::path install::run(const Request& request, const std::function<void(Progress)>& report, const std::atomic<bool>& cancel) {
    DiscSource disc(request.disc);
    if (!request.backgrounds.empty()) check_backgrounds(request.backgrounds);
    if (!request.films.empty()) check_films(request.films);
    std::error_code error;
    fs::create_directories(request.folder, error);
    if (!fs::is_directory(request.folder, error)) throw std::runtime_error(tr("Non riesco a creare la cartella di installazione", "Cannot create the installation folder"));

    const struct {
        const fs::path& from;
        const char* name;
        Step step;
    } extras[] = {{request.backgrounds, backgrounds_name, Step::backgrounds}, {request.films, films_name, Step::films}};
    // Choosing the file that is already installed is fine.
    const auto copied = [&](const auto& extra) { return !extra.from.empty() && !fs::equivalent(extra.from, request.folder / extra.name, error); };
    std::uint64_t needed = disc.image_size() + (64u << 20); // the program is far smaller than that
    for (const auto& track : disc.audio()) needed += track.size;
    for (const auto& extra : extras)
        if (copied(extra)) needed += fs::file_size(extra.from);
    const auto space = fs::space(request.folder, error);
    if (!error && space.available < needed)
        throw std::runtime_error(tr("Nella cartella di installazione servono ", "The installation folder needs ") + std::to_string((needed >> 20) + 1) + tr(" MB liberi, ce ne sono ", " MB free, there are ") +
                                 std::to_string(space.available >> 20));

    const auto program = request.folder / program_name;
    // Made again from the installed game, the disc is still the one of before.
    auto record = read_record(request.folder);
    if (!fs::equivalent(request.disc, program, error)) record.disc = description(request.disc);
    if (!request.backgrounds.empty()) record.backgrounds = description(request.backgrounds);
    if (!request.films.empty()) record.films = description(request.films);
    record.installer = recomp::sha256(recomp::read_file(tools::own_program()));
    fs::remove(request.folder / record_name, error);
    // Left behind when an installation was killed.
    for (const char* name : {program_name, backgrounds_name, films_name}) fs::remove(request.folder / (std::string(name) + ".new"), error);

    write_program(disc, request.runtime, request.runtime_size, program, report, cancel);
    if (!disc.audio().empty()) write_music(disc, request.folder / "music", report, cancel);
    for (const auto& extra : extras) {
        if (!copied(extra)) continue;
        const auto size = fs::file_size(extra.from);
        std::ifstream in(extra.from, std::ios::binary);
        NewFile file(request.folder / extra.name);
        file.copy(in, size, [&](std::uint64_t done) { report({extra.step, static_cast<float>(done) / static_cast<float>(size)}); }, cancel);
        file.finish();
    }
    NewFile file(request.folder / record_name);
    file.out << record.installer << "\n" << record.disc << "\n" << record.backgrounds << "\n" << record.films << "\n";
    file.finish();
    return program;
}
