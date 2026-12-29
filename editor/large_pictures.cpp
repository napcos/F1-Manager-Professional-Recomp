#include "large_pictures.hpp"

#include "recomp/language.hpp"

#include <algorithm>
#include <cstring>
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
    const auto checksum = LargeImages::checksum(width, height, true, numbers, static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    if (const auto it = waiting_.find(owner); it != waiting_.end()) {
        for (const auto& entry : it->second)
            if (entry.checksums[1] == checksum) return entry.picture;
        return {};
    }
    std::error_code error;
    if (!fs::is_regular_file(file(owner), error)) return {};
    const auto bytes = read_file(file(owner));
    if (bytes.size() < 20 || std::memcmp(&bytes[bytes.size() - 8], LargeImages::mark, 8) != 0) return {};
    const auto start = static_cast<std::size_t>(number(bytes, bytes.size() - 12, 4));
    if (start + 8 > bytes.size()) return {};
    const auto arts = static_cast<std::size_t>(number(bytes, start, 4)), looks = static_cast<std::size_t>(number(bytes, start + 4, 4));
    const auto first = start + 8 + arts * art_size;
    if (arts > 1000 || looks > 1000 || first + looks * look_size > bytes.size()) return {};
    for (std::size_t i = 0; i < looks; ++i) {
        const auto at = first + i * look_size;
        const auto art = static_cast<std::size_t>(number(bytes, at + 8, 2));
        if (number(bytes, at, 8) != checksum || art >= arts) continue;
        const auto offset = static_cast<std::size_t>(number(bytes, start + 8 + art * art_size, 4)), size = static_cast<std::size_t>(number(bytes, start + 12 + art * art_size, 4));
        if (offset > bytes.size() || size > bytes.size() - offset) return {};
        return decode_picture({bytes.begin() + static_cast<std::ptrdiff_t>(offset), bytes.begin() + static_cast<std::ptrdiff_t>(offset + size)});
    }
    return {};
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
