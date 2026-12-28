#include "disc_source.hpp"

#include "recomp/attachment.hpp"
#include "recomp/language.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <streambuf>

namespace fs = std::filesystem;
using recomp::tr;
namespace {
constexpr std::uint64_t cooked = 2048, raw = 2352;

std::runtime_error problem(const std::string& text) { return std::runtime_error(text); }

// The 2048 bytes of data in each sector of a file, as if they were a file.
class Sectors : public std::streambuf {
public:
    Sectors(const fs::path& file, std::uint64_t offset, std::uint64_t count, std::uint64_t sector, std::uint64_t header)
        : in_(file, std::ios::binary), offset_(offset), count_(count), sector_(sector), header_(header) {}

protected:
    int_type underflow() override {
        if (gptr() < egptr()) return traits_type::to_int_type(*gptr());
        return load(next_) ? traits_type::to_int_type(*gptr()) : traits_type::eof();
    }
    pos_type seekoff(off_type by, std::ios_base::seekdir from, std::ios_base::openmode mode) override {
        const auto size = static_cast<off_type>(count_ * cooked);
        const auto now = static_cast<off_type>(next_ * cooked) - (egptr() - gptr());
        return seekpos(from == std::ios::beg ? by : from == std::ios::end ? size + by : now + by, mode);
    }
    pos_type seekpos(pos_type to, std::ios_base::openmode) override {
        const auto at = static_cast<off_type>(to);
        if (at < 0 || static_cast<std::uint64_t>(at) > count_ * cooked) return pos_type(off_type(-1));
        const auto number = static_cast<std::uint64_t>(at) / cooked;
        setg(buffer_.data(), buffer_.data(), buffer_.data());
        next_ = number;
        if (at % static_cast<off_type>(cooked) && load(number)) gbump(static_cast<int>(static_cast<std::uint64_t>(at) % cooked));
        return to;
    }

private:
    std::ifstream in_;
    std::uint64_t offset_, count_, sector_, header_, next_ = 0;
    std::array<char, cooked> buffer_{};

    bool load(std::uint64_t number) {
        setg(buffer_.data(), buffer_.data(), buffer_.data());
        if (number >= count_) return false;
        in_.clear();
        in_.seekg(static_cast<std::streamoff>(offset_ + number * sector_ + header_));
        if (!in_.read(buffer_.data(), cooked)) return false;
        setg(buffer_.data(), buffer_.data(), buffer_.data() + cooked);
        next_ = number + 1;
        return true;
    }
};

std::string upper(std::string text) {
    for (auto& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}
bool has_extension(const fs::path& file, const char* wanted) { return upper(file.extension().u8string()) == wanted; }

// Names in a sheet are often in another case than the files, or have a folder in front.
fs::path beside(const fs::path& sheet, std::string name) {
    if (const auto slash = name.find_last_of("/\\"); slash != std::string::npos) name.erase(0, slash + 1);
    const auto exact = sheet.parent_path() / fs::u8path(name);
    std::error_code error;
    if (fs::is_regular_file(exact, error)) return exact;
    for (const auto& entry : fs::directory_iterator(sheet.has_parent_path() ? sheet.parent_path() : fs::path("."), error))
        if (upper(entry.path().filename().u8string()) == upper(name)) return entry.path();
    return {};
}

struct Track {
    int number;
    bool audio;
    std::size_t file;
    std::uint64_t sector;                   // size of one
    std::int64_t gap = -1, start = -1;      // INDEX 00 and 01, in sectors
};
struct Sheet {
    std::vector<fs::path> files;
    std::vector<Track> tracks;
};

Sheet read_sheet(const fs::path& path) {
    std::ifstream in(path);
    if (!in) throw problem(tr("Non riesco a leggere il file CUE", "Cannot read the CUE file"));
    Sheet sheet;
    for (std::string line; std::getline(in, line);) {
        std::istringstream words(line);
        std::string word;
        words >> word;
        word = upper(word);
        if (word == "FILE") {
            const auto first = line.find('"'), last = line.rfind('"');
            std::string name, type;
            if (first != std::string::npos && last > first) {
                name = line.substr(first + 1, last - first - 1);
                type = line.substr(last + 1);
            } else {
                words >> name >> type;
            }
            type = upper(type);
            if (type.find("BINARY") == std::string::npos) throw problem(tr("Il CUE usa file audio separati: serve un CUE con file BIN", "The CUE uses separate audio files: a CUE with BIN files is needed"));
            const auto file = beside(path, name);
            if (file.empty()) throw problem(tr("Accanto al CUE manca il file ", "Next to the CUE there is no file ") + name);
            sheet.files.push_back(file);
        } else if (word == "TRACK") {
            Track track{};
            std::string type;
            words >> track.number >> type;
            type = upper(type);
            track.audio = type == "AUDIO";
            const auto slash = type.find('/');
            track.sector = track.audio ? raw : slash == std::string::npos ? 0 : std::strtoull(type.c_str() + slash + 1, nullptr, 10);
            if (!words || sheet.files.empty() || (track.sector != raw && track.sector != cooked)) throw problem(tr("Il CUE ha una traccia di un tipo sconosciuto", "The CUE has a track of an unknown type"));
            track.file = sheet.files.size() - 1;
            track.gap = track.start = -1;
            sheet.tracks.push_back(track);
        } else if (word == "INDEX" && !sheet.tracks.empty()) {
            int number = -1, minutes = 0, seconds = 0, frames = 0;
            char colon;
            words >> number >> minutes >> colon >> seconds >> colon >> frames;
            if (!words || minutes < 0 || seconds < 0 || frames < 0) throw problem(tr("Il file CUE è danneggiato", "The CUE file is damaged"));
            const auto at = (std::int64_t{minutes} * 60 + seconds) * 75 + frames;
            if (number == 0) sheet.tracks.back().gap = at;
            if (number == 1) sheet.tracks.back().start = at;
        }
    }
    if (sheet.tracks.empty() || sheet.tracks[0].audio) throw problem(tr("Nel CUE non c'è la traccia dei dati", "The CUE has no data track"));
    for (const auto& track : sheet.tracks)
        if (track.start < 0) throw problem(tr("Il file CUE è danneggiato", "The CUE file is damaged"));
    return sheet;
}

// The sheet that belongs to a BIN file, or an empty path.
fs::path find_sheet(const fs::path& bin) {
    for (const char* extension : {".cue", ".CUE", ".Cue"}) {
        auto sheet = bin;
        sheet.replace_extension(extension);
        std::error_code error;
        if (fs::is_regular_file(sheet, error)) return sheet;
    }
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(bin.parent_path(), error)) {
        if (!has_extension(entry.path(), ".CUE")) continue;
        try {
            for (const auto& file : read_sheet(entry.path()).files)
                if (fs::equivalent(file, bin)) return entry.path();
        } catch (const std::exception&) {
            // Another game's.
        }
    }
    return {};
}
}

DiscSource::DiscSource(const fs::path& file) {
    std::error_code error;
    if (!fs::is_regular_file(file, error)) throw problem(tr("Il file del disco non esiste", "The disc file does not exist"));
    if (std::ifstream in(file, std::ios::binary); in) {
        const auto inside = recomp::Attachment::find(in, recomp::Attachment::disc);
        if (inside.length) {
            open_data(file, inside.offset, inside.length);
            return;
        }
    }
    fs::path sheet = has_extension(file, ".CUE") ? file : has_extension(file, ".BIN") ? find_sheet(fs::absolute(file)) : fs::path();
    if (sheet.empty()) open_data(file, 0, fs::file_size(file));
    else open_sheet(sheet);
}
DiscSource::~DiscSource() = default;

void DiscSource::close() {
    disc_.reset();
    image_.reset();
    sectors_.reset();
}

std::vector<std::uint8_t> DiscSource::read(const std::string& name) {
    const auto* file = disc_->find(name);
    if (!file) return {};
    std::vector<std::uint8_t> bytes(file->size);
    disc_->read(*file, 0, bytes.data(), file->size);
    return bytes;
}

bool DiscSource::has(const std::string& name) const { return disc_->find(name) != nullptr; }

void DiscSource::open_data(const fs::path& file, std::uint64_t offset, std::uint64_t size) {
    // Sectors copied whole start with a mark, and the mode is in byte 15.
    std::uint8_t start[24]{};
    {
        std::ifstream in(file, std::ios::binary);
        in.seekg(static_cast<std::streamoff>(offset));
        in.read(reinterpret_cast<char*>(start), sizeof start);
    }
    constexpr std::uint8_t mark[12] = {0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0};
    const bool whole = !std::memcmp(start, mark, sizeof mark);
    const auto sector = whole ? raw : cooked;
    const auto count = size / sector;
    sectors_ = std::make_unique<Sectors>(file, offset, count, sector, whole ? (start[15] == 2 ? 24 : 16) : 0);
    image_ = std::make_unique<std::istream>(sectors_.get());
    image_size_ = count * cooked;
    try {
        disc_ = std::make_unique<recomp::Disc>(*image_, 0, image_size_);
    } catch (const std::exception&) {
        throw problem(tr("Questo file non è l'immagine di un CD, oppure è incompleto", "This file is not a CD image, or it is incomplete"));
    }
}

void DiscSource::open_sheet(const fs::path& path) {
    const auto sheet = read_sheet(path);
    // Tracks of the same file follow each other. Before one of them, its file
    // may hold tracks with sectors of another size.
    std::vector<std::uint64_t> starts, ends;
    std::uint64_t offset = 0;      // in bytes, of the current sector
    std::int64_t sector = 0;
    for (std::size_t i = 0; i < sheet.tracks.size(); ++i) {
        const auto& track = sheet.tracks[i];
        const bool first = !i || sheet.tracks[i - 1].file != track.file;
        if (first) offset = 0, sector = 0;
        const auto begin = track.gap >= 0 ? track.gap : track.start;
        if (begin < sector || track.start < begin) throw problem(tr("Il file CUE è danneggiato", "The CUE file is damaged"));
        if (!first) offset += static_cast<std::uint64_t>(begin - sector) * sheet.tracks[i - 1].sector;
        else offset += static_cast<std::uint64_t>(begin) * track.sector;
        if (!first) ends.back() = offset;
        offset += static_cast<std::uint64_t>(track.start - begin) * track.sector;
        sector = track.start;
        const auto size = fs::file_size(sheet.files[track.file]);
        if (offset >= size) throw problem(tr("Il file BIN è incompleto: finisce prima della traccia ", "The BIN file is incomplete: it ends before track ") + std::to_string(track.number));
        starts.push_back(offset);
        ends.push_back(size);
    }
    open_data(sheet.files[sheet.tracks[0].file], starts[0], ends[0] - starts[0]);
    for (std::size_t i = 1; i < sheet.tracks.size(); ++i) {
        const auto& track = sheet.tracks[i];
        if (track.audio) audio_.push_back({track.number, sheet.files[track.file], starts[i], (ends[i] - starts[i]) / raw * raw});
    }
}
