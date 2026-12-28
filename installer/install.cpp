#include "install.hpp"

#include "convert.hpp"
#include "edition.hpp"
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
constexpr char backgrounds_name[] = "f1-hd.dat";

[[noreturn]] void disk_full() { throw std::runtime_error(tr("Non riesco a scrivere: il disco è pieno o la cartella non è scrivibile", "Cannot write: the disk is full or the folder is read-only")); }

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
            if (!in.read(buffer.data(), static_cast<std::streamsize>(part))) throw std::runtime_error(tr("Non riesco a leggere tutto il file del disco", "Cannot read the whole disc file"));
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
        if (error) throw std::runtime_error(tr("Non riesco a sostituire ", "Cannot replace ") + path_.filename().u8string() + tr(". Il gioco è ancora aperto?", ". Is the game still open?"));
        finished_ = true;
    }
    std::ofstream out;

private:
    fs::path path_, unfinished_;
    bool finished_ = false;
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
    std::string installer, disc, backgrounds;
};
Record read_record(const fs::path& folder) {
    std::ifstream in(folder / install::record_name, std::ios::binary);
    Record record;
    std::getline(in, record.installer);
    std::getline(in, record.disc);
    std::getline(in, record.backgrounds);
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

bool install::is_current(const fs::path& folder, const fs::path& disc, const fs::path& backgrounds) {
    std::error_code error;
    if (!fs::is_regular_file(folder / program_name, error)) return false;
    const auto record = read_record(folder);
    const auto same = [&](const fs::path& file, const std::string& used) { return file.empty() || (!used.empty() && description(file) == used); };
    return same(disc, record.disc) && same(backgrounds, record.backgrounds) && (backgrounds.empty() || fs::is_regular_file(folder / backgrounds_name, error)) &&
           record.installer == recomp::sha256(recomp::read_file(tools::own_program()));
}

void install::check_backgrounds(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    char start[5];
    if (!in.read(start, sizeof start) || std::memcmp(start, "F1MHD", sizeof start) != 0) throw std::runtime_error(tr("Questo non è un file f1-hd.dat", "This is not an f1-hd.dat file"));
}

void install::write_program(DiscSource& disc, const std::uint8_t* runtime, std::uint64_t runtime_size, const fs::path& to,
                            const std::function<void(Progress)>& report, const std::atomic<bool>& cancel) {
    using recomp::Attachment;
    report({Step::check, -1});
    const auto source = recognize(disc);
    report({Step::convert, -1});
    std::vector<std::uint8_t> game;
    {
        const WorkFolder work;
        game = convert_game(source.program, source.resources, payload::hints(hints_of(source.edition)), payload::hints("drivers"), payload::includes(), work.path, cancel).write();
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
}

fs::path install::run(const Request& request, const std::function<void(Progress)>& report, const std::atomic<bool>& cancel) {
    DiscSource disc(request.disc);
    if (!request.backgrounds.empty()) check_backgrounds(request.backgrounds);
    std::error_code error;
    fs::create_directories(request.folder, error);
    if (!fs::is_directory(request.folder, error)) throw std::runtime_error(tr("Non riesco a creare la cartella di installazione", "Cannot create the installation folder"));

    const auto backgrounds = request.folder / backgrounds_name;
    // Choosing the file that is already installed is fine.
    const bool copy_backgrounds = !request.backgrounds.empty() && !fs::equivalent(request.backgrounds, backgrounds, error);
    std::uint64_t needed = disc.image_size() + (64u << 20); // the program is far smaller than that
    for (const auto& track : disc.audio()) needed += track.size;
    if (copy_backgrounds) needed += fs::file_size(request.backgrounds);
    const auto space = fs::space(request.folder, error);
    if (!error && space.available < needed)
        throw std::runtime_error(tr("Nella cartella di installazione servono ", "The installation folder needs ") + std::to_string((needed >> 20) + 1) + tr(" MB liberi, ce ne sono ", " MB free, there are ") +
                                 std::to_string(space.available >> 20));

    const auto program = request.folder / program_name;
    // Made again from the installed game, the disc is still the one of before.
    auto record = read_record(request.folder);
    if (!fs::equivalent(request.disc, program, error)) record.disc = description(request.disc);
    if (!request.backgrounds.empty()) record.backgrounds = description(request.backgrounds);
    record.installer = recomp::sha256(recomp::read_file(tools::own_program()));
    fs::remove(request.folder / record_name, error);
    // Left behind when an installation was killed.
    for (const char* name : {program_name, backgrounds_name}) fs::remove(request.folder / (std::string(name) + ".new"), error);

    write_program(disc, request.runtime, request.runtime_size, program, report, cancel);
    if (!disc.audio().empty()) write_music(disc, request.folder / "music", report, cancel);
    if (copy_backgrounds) {
        const auto size = fs::file_size(request.backgrounds);
        std::ifstream in(request.backgrounds, std::ios::binary);
        NewFile file(backgrounds);
        file.copy(in, size, [&](std::uint64_t done) { report({Step::backgrounds, static_cast<float>(done) / static_cast<float>(size)}); }, cancel);
        file.finish();
    }
    NewFile file(request.folder / record_name);
    file.out << record.installer << "\n" << record.disc << "\n" << record.backgrounds << "\n";
    file.finish();
    return program;
}
