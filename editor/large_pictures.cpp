#include "large_pictures.hpp"

#include "recomp/language.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace fs = std::filesystem;
using recomp::LargeImages;
using recomp::tr;
namespace editor {
namespace {
constexpr std::size_t look_size = 8 + sizeof(LargeImages::Look), art_size = 16;

void add(Bytes& to, std::uint64_t value, int bytes) {
    for (int i = 0; i < bytes; ++i) to.push_back(static_cast<std::uint8_t>(value >> 8 * i));
}
std::uint64_t number(const Bytes& from, std::size_t at, int bytes) {
    std::uint64_t value = 0;
    for (int i = 0; i < bytes; ++i) value |= std::uint64_t{from[at + static_cast<std::size_t>(i)]} << 8 * i;
    return value;
}
}

LargePictures::Entry LargePictures::entry(const std::uint8_t* numbers, int width, int height, const Palette& palette, Picture picture) {
    const auto size = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    Entry entry{};
    for (const bool solid : {false, true}) entry.checksums[solid] = LargeImages::checksum(width, height, solid, numbers, size);
    entry.look.flags = LargeImages::own;
    // The game sees by these how far it has faded the picture out.
    std::array<std::size_t, 256> uses{};
    for (std::size_t i = 0; i < size; ++i) ++uses[numbers[i]];
    uses[0] = 0;
    for (std::size_t i = 1; i < 256; ++i) uses[i] *= *std::max_element(palette[i].begin(), palette[i].end()); // bright ones tell more
    for (; entry.look.samples < 4; ++entry.look.samples) {
        const auto most = std::max_element(uses.begin(), uses.end());
        if (!*most) break;
        const auto which = static_cast<std::size_t>(most - uses.begin());
        entry.look.numbers[entry.look.samples] = static_cast<std::uint8_t>(which);
        std::copy(palette[which].begin(), palette[which].end(), entry.look.colours[entry.look.samples]);
        *most = 0;
    }
    entry.picture = std::move(picture);
    return entry;
}

std::optional<Picture> LargePictures::find(const std::string& owner, const std::uint8_t* numbers, int width, int height) const {
    const auto it = waiting_.find(owner);
    if (it == waiting_.end()) return find_in(file(owner), numbers, width, height);
    const auto checksum = LargeImages::checksum(width, height, true, numbers, static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    for (const auto& entry : it->second)
        if (entry.checksums[1] == checksum) return entry.picture;
    return {};
}

std::optional<Picture> LargePictures::find_in(const fs::path& path, const std::uint8_t* numbers, int width, int height) {
    std::ifstream in(path, std::ios::binary);
    // Only the wanted parts, because the file can be large.
    std::error_code error;
    const auto whole = in ? fs::file_size(path, error) : 0;
    const auto read = [&](std::uint64_t at, std::uint64_t size) {
        Bytes bytes;
        if (error || at > whole || size > whole - at) return bytes;
        bytes.resize(static_cast<std::size_t>(size));
        in.seekg(static_cast<std::streamoff>(at));
        if (!in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size))) bytes.clear();
        return bytes;
    };
    if (whole < 20) return {};
    const auto end = read(whole - 12, 12);
    if (end.empty() || std::memcmp(&end[4], LargeImages::mark, 8) != 0) return {};
    const auto start = number(end, 0, 4);
    const auto head = read(start, 8);
    if (head.empty()) return {};
    const auto arts = number(head, 0, 4), looks = number(head, 4, 4);
    if (arts > 0x10000 || looks > 1000000) return {};
    const auto table = read(start + 8 + arts * art_size, looks * look_size);
    const auto checksum = LargeImages::checksum(width, height, true, numbers, static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    for (std::size_t at = 0; at < table.size(); at += look_size) {
        const auto art = number(table, at + 8, 2);
        if (number(table, at, 8) != checksum || art >= arts) continue;
        const auto places = read(start + 8 + art * art_size, art_size);
        if (places.empty()) return {};
        const auto colours = read(number(places, 0, 4), number(places, 4, 4)), cover = read(number(places, 8, 4), number(places, 12, 4));
        if (colours.empty()) return {};
        auto picture = decode_picture(colours);
        // A second one with the same size says how opaque that of a texture is.
        if (!cover.empty() && table[at + 12] == LargeImages::texture)
            if (const auto second = decode_picture(cover); second.width == picture.width && second.height == picture.height)
                for (std::size_t i = 3; i < picture.pixels.size(); i += 4) picture.pixels[i] = second.pixels[i];
        return picture;
    }
    return {};
}

bool LargePictures::has(const std::string& owner) const {
    if (const auto found = waiting_.find(owner); found != waiting_.end()) return !found->second.empty();
    std::error_code error;
    return fs::exists(file(owner), error);
}

void LargePictures::save() {
    for (const auto& [owner, entries] : waiting_) {
        if (entries.empty()) {
            std::error_code error;
            fs::remove(file(owner), error);
            if (error) throw std::runtime_error(tr("Non riesco a togliere ", "Cannot remove ") + file(owner).filename().u8string());
            continue;
        }
        Bytes bytes, images;
        const auto count = entries.size();
        const auto body = 8 + count * (art_size + 2 * look_size);
        add(bytes, count, 4), add(bytes, 2 * count, 4);
        for (const auto& entry : entries) {
            const auto image = encode_png(entry.picture);
            add(bytes, body + images.size(), 4), add(bytes, image.size(), 4), add(bytes, 0, 8);
            images.insert(images.end(), image.begin(), image.end());
        }
        for (std::size_t i = 0; i < count; ++i) {
            for (const auto checksum : entries[i].checksums) {
                const auto& look = entries[i].look;
                add(bytes, checksum, 8), add(bytes, i, 2), add(bytes, 0, 2);
                bytes.insert(bytes.end(), {look.kind, look.colour, look.flags, look.samples});
                bytes.insert(bytes.end(), std::begin(look.numbers), std::end(look.numbers));
                for (const auto& colour : look.colours) bytes.insert(bytes.end(), std::begin(colour), std::end(colour));
            }
        }
        bytes.insert(bytes.end(), images.begin(), images.end());
        add(bytes, 0, 4);
        bytes.insert(bytes.end(), std::begin(LargeImages::mark), std::end(LargeImages::mark));
        write_file(file(owner), bytes);
    }
    waiting_.clear();
}

void LargePictures::remove_all() {
    waiting_.clear();
    std::error_code error;
    std::vector<fs::path> files;
    for (fs::directory_iterator it(folder_, error), end; !error && it != end; it.increment(error))
        if (it->path().extension() == ".dat") files.push_back(it->path());
    for (const auto& one : files)
        if (!fs::remove(one, error) || error) throw std::runtime_error(tr("Non riesco a togliere ", "Cannot remove ") + one.filename().u8string());
}
}
