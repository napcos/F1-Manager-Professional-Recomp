#include "game_files.hpp"

#include "recomp/attachment.hpp"
#include "recomp/history.hpp"
#include "recomp/language.hpp"

#include <iterator>
#include <stdexcept>

namespace fs = std::filesystem;
using recomp::tr;
namespace editor {
Bytes read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error(tr("Non riesco a leggere ", "Cannot read ") + path.filename().u8string());
    return {std::istreambuf_iterator<char>(in), {}};
}

void write_file(const fs::path& path, const Bytes& contents) {
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    auto unfinished = path;
    unfinished += ".new";
    std::ofstream out(unfinished, std::ios::binary);
    out.write(reinterpret_cast<const char*>(contents.data()), static_cast<std::streamsize>(contents.size()));
    out.close();
    if (out) fs::rename(unfinished, path, error);
    if (!out || error) {
        fs::remove(unfinished, error);
        throw std::runtime_error(tr("Non riesco a scrivere ", "Cannot write ") + path.filename().u8string() + tr(": il disco è pieno, la cartella non è scrivibile o il gioco è aperto", ": the disk is full, the folder cannot be written to or the game is open"));
    }
}

GameFiles::GameFiles(const fs::path& program) : folder_(program.parent_path()), data_(folder_ / "f1-data"), program_(program, std::ios::binary) {
    if (!program_) throw std::runtime_error(tr("Non trovo il gioco installato", "Cannot find the installed game"));
    const auto image = recomp::Attachment::find(program_, recomp::Attachment::disc);
    if (!image.length) throw std::runtime_error(tr("Il programma installato non contiene il gioco", "The installed program does not contain the game"));
    disc_ = std::make_unique<recomp::Disc>(program_, image.offset, image.length);
    english_ = disc_->find("DATA97_E/TEAMS.DAT") != nullptr;
}

std::string GameFiles::own_name(std::string name) const {
    if (english_)
        for (const char* mark : {"_I/", "_I."})
            if (const auto at = name.find(mark); at != std::string::npos) name[at + 1] = 'E';
    return name;
}
fs::path GameFiles::place(const std::string& name) const {
    if (name == history) return data_ / fs::path(recomp::History::for_new_games).relative_path();
    return data_ / recomp::Disc::normalize(own_name(name));
}

Bytes GameFiles::original(const std::string& name) {
    const auto* file = disc_->find(own_name(name));
    if (!file) throw std::runtime_error(tr("Nel gioco manca ", "The game lacks ") + own_name(name));
    return original(name, 0, file->size);
}

Bytes GameFiles::original(const std::string& name, std::uint32_t offset, std::uint32_t size) {
    const auto* file = disc_->find(own_name(name));
    Bytes contents(size);
    if (!file || disc_->read(*file, offset, contents.data(), size) != size) throw std::runtime_error(tr("Nel gioco manca una parte di ", "The game lacks a part of ") + own_name(name));
    return contents;
}

bool GameFiles::changed(const std::string& name) const {
    std::error_code error;
    return fs::is_regular_file(place(name), error);
}
Bytes GameFiles::read(const std::string& name) { return changed(name) ? read_file(place(name)) : original(name); }
void GameFiles::write(const std::string& name, const Bytes& contents) { write_file(place(name), contents); }
void GameFiles::restore(const std::string& name) {
    std::error_code error;
    fs::remove(place(name), error);
    if (error) throw std::runtime_error(tr("Non riesco a togliere ", "Cannot remove ") + own_name(name) + tr(" modificato", " that was changed"));
}
}
