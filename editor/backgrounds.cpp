#include "backgrounds.hpp"

#include "recomp/backgrounds.hpp"
#include "recomp/language.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <stdexcept>

namespace fs = std::filesystem;
using recomp::OwnBackground;
using recomp::tr;
namespace editor {
namespace {
constexpr struct {
    std::uint32_t checksum;
    recomp::Text name;
} names[] = {
#include "background_names.inc"
};
constexpr double shape = static_cast<double>(OwnBackground::width) / OwnBackground::height;
constexpr int most_pixels = 3840 * 2160 * 2; // of a picture that goes to the game as it is
}

Backgrounds::Backgrounds(const fs::path& file, const fs::path& folder) : file_(file), folder_(folder) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return;
    // See tools/hd/pack.py.
    const auto word = [&in] {
        std::uint8_t b[4] = {};
        in.read(reinterpret_cast<char*>(b), 4);
        return b[0] | std::uint32_t{b[1]} << 8 | std::uint32_t{b[2]} << 16 | std::uint32_t{b[3]} << 24;
    };
    char magic[8];
    if (!in.read(magic, 8) || std::memcmp(magic, "F1MHD002", 8) != 0) throw std::runtime_error(tr("f1-hd.dat è di un'altra versione", "f1-hd.dat is of another version"));
    const auto count = word();
    word(), word(); // the icons
    if (count > 1000) throw std::runtime_error(tr("f1-hd.dat è danneggiato", "f1-hd.dat is damaged"));
    Bytes pixels(640 * 480);
    for (std::uint32_t i = 0; i < count; ++i) {
        Entry entry{};
        entry.art_offset = word(), entry.art_size = word(), entry.team_offset = word(), entry.team_size = word();
        in.seekg(7 * 4 + 256 + 768, std::ios::cur);
        in.read(reinterpret_cast<char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
        if (!in) throw std::runtime_error(tr("f1-hd.dat è incompleto", "f1-hd.dat is incomplete"));
        entry.checksum = OwnBackground::checksum(pixels.data(), pixels.size());
        const auto known = std::find_if(std::begin(names), std::end(names), [&](const auto& n) { return n.checksum == entry.checksum; });
        entry.name = known == std::end(names) ? recomp::Text{nullptr, nullptr} : known->name;
        entry.number = i + 1;
        entry.order = static_cast<std::size_t>(known - std::begin(names));
        entries_.push_back(entry);
    }
    for (auto films = word(); in && films; --films) {
        const auto picture = word();
        for (int k = 0; k < 4; ++k) word();
        const auto frames = word();
        if (picture < entries_.size()) entries_[picture].film = true;
        in.seekg(8 + std::streamoff{16} * frames, std::ios::cur);
    }
    std::stable_sort(entries_.begin(), entries_.end(), [](const Entry& a, const Entry& b) { return a.order < b.order; });
}

Bytes Backgrounds::read(std::uint32_t offset, std::uint32_t size) const {
    std::ifstream in(file_, std::ios::binary);
    Bytes out(std::min<std::uint32_t>(size, 64u << 20));
    in.seekg(offset);
    if (!in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()))) throw std::runtime_error(tr("f1-hd.dat è incompleto", "f1-hd.dat is incomplete"));
    return out;
}

bool Backgrounds::changed(int number) const { return !OwnBackground::find(folder_, entries_[static_cast<std::size_t>(number)].checksum).file.empty(); }
Picture Backgrounds::original(const Entry& entry) const { return decode_picture(read(entry.art_offset, entry.art_size)); }

Picture Backgrounds::picture(int number) const {
    const auto& entry = entries_[static_cast<std::size_t>(number)];
    const auto own = OwnBackground::find(folder_, entry.checksum);
    return own.file.empty() ? original(entry) : cropped(decode_picture(read_file(own.file)), shape);
}

void Backgrounds::export_to(int number, const fs::path& file) const {
    const auto& entry = entries_[static_cast<std::size_t>(number)];
    const auto own = OwnBackground::find(folder_, entry.checksum);
    write_file(file, own.file.empty() ? read(entry.art_offset, entry.art_size) : read_file(own.file));
}

std::string Backgrounds::name(int number) const {
    const auto& entry = entries_[static_cast<std::size_t>(number)];
    return entry.name.italian ? entry.name.get() : tr("Altro sfondo ", "Other background ") + std::to_string(entry.number);
}

const char* Backgrounds::extension(int number) const {
    const auto& entry = entries_[static_cast<std::size_t>(number)];
    const auto own = OwnBackground::find(folder_, entry.checksum);
    const bool jpeg = own.file.empty() ? read(entry.art_offset, 1)[0] == 0xff : own.file.extension() == ".jpg";
    return jpeg ? "jpg" : "png";
}

// Whether the areas in the team's colour look the same: then the picture is a
// changed copy of the original.
bool Backgrounds::like_original(const Entry& entry, const Picture& picture) const {
    const auto old = original(entry);
    if (!entry.team_size || old.width != picture.width || old.height != picture.height) return false;
    const auto mask = decode_picture(read(entry.team_offset, entry.team_size));
    if (mask.width != 2 * old.width || mask.height != old.height) return false;
    std::int64_t off = 0, count = 0;
    for (int y = 0; y < old.height; y += 3) {
        for (int x = 0; x < old.width; x += 3) {
            if (mask.at(x, y)[0] < 128) continue;
            for (int c = 0; c < 3; ++c) off += std::abs(old.at(x, y)[c] - picture.at(x, y)[c]);
            count += 3;
        }
    }
    return count > 0 && off < count * 14;
}

void Backgrounds::replace(int number, const fs::path& file) {
    const auto& entry = entries_[static_cast<std::size_t>(number)];
    auto contents = read_file(file);
    auto picture = decode_picture(contents);
    const bool jpeg = contents.size() > 2 && contents[0] == 0xff && contents[1] == 0xd8, png = contents.size() > 2 && contents[0] == 0x89 && contents[1] == 'P';
    const bool opaque = [&] {
        for (std::size_t i = 3; i < picture.pixels.size(); i += 4)
            if (picture.pixels[i] != 255) return false;
        return true;
    }();
    if (static_cast<std::int64_t>(picture.width) * picture.height > most_pixels) {
        picture = resized(cropped(flattened(picture), shape), OwnBackground::width * 4, OwnBackground::height * 4);
        contents = encode_png(picture);
    } else if (!(jpeg || png) || !opaque) {
        picture = flattened(picture);
        contents = encode_png(picture);
    }
    const bool team = like_original(entry, picture);
    // The new one first, so that a full disk does not lose the old one.
    const auto name = folder_ / OwnBackground::name(entry.checksum, team, contents[0] == 0xff);
    write_file(name, contents);
    std::error_code ignored;
    for (const bool with_team : {false, true})
        for (const bool as_jpeg : {false, true})
            if (const auto other = folder_ / OwnBackground::name(entry.checksum, with_team, as_jpeg); other != name) fs::remove(other, ignored);
}

void Backgrounds::restore(int number) {
    const auto& entry = entries_[static_cast<std::size_t>(number)];
    for (auto own = OwnBackground::find(folder_, entry.checksum); !own.file.empty(); own = OwnBackground::find(folder_, entry.checksum)) {
        std::error_code error;
        if (!fs::remove(own.file, error) || error) throw std::runtime_error(tr("Non riesco a togliere ", "Cannot remove ") + own.file.filename().u8string());
    }
}

bool Backgrounds::can_keep_team(int number) const {
    const auto& entry = entries_[static_cast<std::size_t>(number)];
    const auto own = OwnBackground::find(folder_, entry.checksum);
    if (!entry.team_size || own.file.empty()) return false;
    const auto mine = decode_picture(read_file(own.file)), old = original(entry);
    return mine.width == old.width && mine.height == old.height;
}
bool Backgrounds::keeps_team(int number) const { return OwnBackground::find(folder_, entries_[static_cast<std::size_t>(number)].checksum).team; }
void Backgrounds::keep_team(int number, bool keep) {
    const auto& entry = entries_[static_cast<std::size_t>(number)];
    const auto own = OwnBackground::find(folder_, entry.checksum);
    if (own.file.empty() || own.team == keep) return;
    std::error_code error;
    fs::rename(own.file, folder_ / OwnBackground::name(entry.checksum, keep, own.file.extension() == ".jpg"), error);
    if (error) throw std::runtime_error(tr("Non riesco a cambiare ", "Cannot change ") + own.file.filename().u8string());
}
}
