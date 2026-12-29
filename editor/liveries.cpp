#include "liveries.hpp"

#include "recomp/language.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>

using recomp::tr;
namespace editor {
namespace {
constexpr char file_name[] = "3D.RSC";
// In the order of TEAMS.DAT, as in the game's program.
constexpr const char* cars[Liveries::teams] = {"BENE", "WILL", "FERR", "MCLA", "JORD", "SAUB", "LIGI", "TYRR", "ARRO", "MINA", "STEW", "LOLA"};
constexpr char car_file[] = "MONACO.MOD", car_name[] = "Wagen01-fill"; // each circuit has the same car
// The colours on the track: in F1_I.RSC, or in the English F1_E.RSC. Those
// from 192 on belong to the team's screens.
constexpr std::uint32_t italian_palette = 10348394, english_palette = 10245479;
constexpr std::size_t last_colour = 191;

[[noreturn]] void unknown() { throw std::runtime_error(tr("Il file 3D.RSC non è quello che conosco", "The file 3D.RSC is not the one I know")); }

// This file has the lowest byte first in its table, and the highest one in the parts.
std::uint32_t number(const Bytes& from, std::size_t at, bool highest_first) {
    if (at + 4 > from.size()) unknown();
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < 4; ++i) value |= std::uint32_t{from[at + i]} << 8 * (highest_first ? 3 - i : i);
    return value;
}
float real(const Bytes& from, std::size_t at) {
    const auto bits = number(from, at, true);
    float value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

struct Range {
    std::size_t start, end;
};
Range entry(const Bytes& file, const std::string& name) {
    constexpr std::size_t size = 24, name_at = 10;
    const auto count = number(file, 0, false);
    for (std::size_t i = 0; i < count; ++i) {
        const auto at = 8 + i * size;
        if (at + size > file.size()) unknown();
        const auto* text = reinterpret_cast<const char*>(&file[at + name_at]);
        if (std::string(text, std::find(text, text + size - name_at, '\0')) != name) continue;
        const std::size_t start = number(file, at, false), length = number(file, at + 4, false);
        if (start > file.size() || length > file.size() - start) unknown();
        return {start, start + length};
    }
    unknown();
}
// Of one part after the other: u32 kind, u32 length, contents.
template <class Work>
void parts(const Bytes& file, Range range, const Work& work) {
    while (range.end - range.start >= 8) {
        const auto kind = number(file, range.start, true), length = number(file, range.start + 4, true);
        range.start += 8;
        if (length > range.end - range.start) return;
        if (!work(kind, range.start, length)) return;
        range.start += length;
    }
}

Picture mirrored(const Picture& picture) {
    Picture out(picture.width, picture.height);
    for (int y = 0; y < picture.height; ++y)
        for (int x = 0; x < picture.width; ++x) std::copy_n(picture.at(picture.width - 1 - x, y), 4, out.at(x, y));
    return out;
}
std::string owner(int livery) { return "livrea-" + std::to_string(livery); }
}

Liveries::Liveries(GameFiles& files, const std::filesystem::path& high_definition)
    : files_(files), high_definition_(high_definition), large_(files.large_pictures()), file_(files.read(file_name)), original_(files.original(file_name)) {
    if (file_.size() != original_.size()) unknown();
    for (std::size_t i = 0; i < count; ++i) {
        char name[16];
        if (i < teams) std::snprintf(name, sizeof name, "CAR_%s.8", cars[i]);
        else std::snprintf(name, sizeof name, "TC%02d.8", static_cast<int>(i - teams + 1));
        parts(original_, entry(original_, name), [&](std::uint32_t kind, std::size_t at, std::size_t length) {
            constexpr std::uint32_t pixels = 33;
            if (kind != pixels) return true;
            if (length != 8 + size * size) unknown();
            starts_[i] = static_cast<std::uint32_t>(at + 8);
            return false;
        });
        if (!starts_[i]) unknown();
        for (std::size_t k = 0; k < size * size; ++k) usable_[original_[starts_[i] + k]] = true;
    }
    usable_[0] = false; // nothing is there
    std::fill(usable_.begin() + last_colour + 1, usable_.end(), false);
    const auto colours = files.original("F1_I.RSC", files.english() ? english_palette : italian_palette, 768);
    for (std::size_t i = 0; i < 768; ++i) palette_[i / 3][i % 3] = static_cast<std::uint8_t>(std::min<int>(colours[i], 63) * 255 / 63);

    // The car: corners, their places in the texture, and triangles.
    auto range = entry(original_, car_file);
    const auto begin = original_.begin();
    const auto found = std::search(begin + static_cast<std::ptrdiff_t>(range.start), begin + static_cast<std::ptrdiff_t>(range.end), car_name, car_name + sizeof car_name);
    if (found == begin + static_cast<std::ptrdiff_t>(range.end)) unknown();
    range.start = static_cast<std::size_t>(found - begin) + sizeof car_name;
    std::vector<Corner> all;
    parts(original_, range, [&](std::uint32_t kind, std::size_t at, std::size_t length) {
        constexpr std::uint32_t places = 0x17, texture_places = 0x18, triangles = 0x35;
        const std::size_t many = length >= 4 ? number(original_, at, true) : 0;
        at += 4;
        if (kind == places) {
            if (many > 10000 || length != 4 + many * 12) unknown();
            for (std::size_t i = 0; i < many; ++i, at += 12) all.push_back({real(original_, at), real(original_, at + 4), real(original_, at + 8), 0, 0});
        } else if (kind == texture_places) {
            if (many != all.size() || length != 4 + many * 8) unknown();
            for (auto& corner : all) corner.u = real(original_, at), corner.v = real(original_, at + 4), at += 8;
        } else if (kind == triangles) {
            constexpr std::size_t each = 9;
            if (many > 10000 || length != 4 + many * each) unknown();
            for (std::size_t i = 0; i < many; ++i)
                for (std::size_t k = 0; k < 3; ++k) {
                    const auto which = static_cast<std::size_t>(original_[at + i * each + k * 2] << 8 | original_[at + i * each + k * 2 + 1]);
                    if (which >= all.size()) unknown();
                    corners_.push_back(all[which]);
                }
            return false;
        }
        return true;
    });
    if (corners_.empty()) unknown();
}

Picture Liveries::picture(int n) const {
    const auto* numbers = &file_[starts_[static_cast<std::size_t>(n)]];
    if (auto own = large_.find(owner(n), numbers, size, size)) return mirrored(*own);
    if (auto drawn = LargePictures::find_in(high_definition_, numbers, size, size)) return mirrored(*drawn);
    Picture out(size, size);
    for (std::size_t i = 0; i < size * size; ++i) {
        std::copy(palette_[numbers[i]].begin(), palette_[numbers[i]].end(), &out.pixels[i * 4]);
        out.pixels[i * 4 + 3] = numbers[i] ? 255 : 0;
    }
    return mirrored(out);
}

bool Liveries::changed(int n) const {
    const auto start = static_cast<std::ptrdiff_t>(starts_[static_cast<std::size_t>(n)]);
    return !std::equal(file_.begin() + start, file_.begin() + start + size * size, original_.begin() + start);
}

void Liveries::set(int n, const Picture& picture) {
    if (std::abs(picture.width - picture.height) * 50 > picture.width)
        throw std::runtime_error(tr("L'immagine deve essere quadrata: esporta la livrea e modifica quella", "The picture must be square: export the livery and edit that"));
    const auto start = starts_[static_cast<std::size_t>(n)];
    const auto whole = mirrored(filled(picture));
    auto numbers = to_palette(resized(whole, size, size), palette_, usable_);
    // The car has holes where the original has nothing.
    Picture holes(size, size);
    for (std::size_t i = 0; i < numbers.size(); ++i) {
        const bool there = original_[start + i] != 0;
        if (!there) numbers[i] = 0;
        std::fill_n(&holes.pixels[i * 4], 3, std::uint8_t{255});
        holes.pixels[i * 4 + 3] = there ? 255 : 0;
    }
    constexpr int large = size * LargePictures::scale;
    auto fine = resized(whole, large, large);
    holes = resized(holes, large, large);
    for (std::size_t i = 3; i < fine.pixels.size(); i += 4) fine.pixels[i] = static_cast<std::uint8_t>(std::clamp((holes.pixels[i] - 128) * 3 + 128, 0, 255));
    std::copy(numbers.begin(), numbers.end(), file_.begin() + start);
    large_.set(owner(n), {LargePictures::entry(numbers.data(), size, size, palette_, std::move(fine))});
    changed_ = true;
}

void Liveries::restore(int n) {
    const auto start = static_cast<std::ptrdiff_t>(starts_[static_cast<std::size_t>(n)]);
    std::copy_n(original_.begin() + start, size * size, file_.begin() + start);
    large_.remove(owner(n));
    changed_ = true;
}

void Liveries::save() {
    if (!changed_) return;
    if (file_ == original_) files_.restore(file_name);
    else files_.write(file_name, file_);
    large_.save();
    changed_ = false;
}

Picture Liveries::car(const Picture& livery, double turn, double above, int width, int height) const {
    constexpr int samples = 2; // in each direction, for each pixel
    constexpr double distance = 12, half_width = 2.35, room = 0.95;
    const int across = width * samples, down = height * samples;
    // About as many pixels as are seen.
    const auto texture = resized(livery, std::clamp(across, 256, 1024), std::clamp(across, 256, 1024));
    struct Place {
        double x, y, near, u, v; // the last two also times "near"
    };
    std::vector<Place> places;
    double widest = half_width / distance, highest = 1e-3; // so that the size only changes where it must
    for (const auto& c : corners_) {
        const double x = c.x * std::cos(turn) + c.z * std::sin(turn), back = c.z * std::cos(turn) - c.x * std::sin(turn);
        const double y = c.y * std::cos(above) - back * std::sin(above), near = 1 / (distance - c.y * std::sin(above) - back * std::cos(above));
        places.push_back({x * near, y * near, near, c.u * near, c.v * near});
        widest = std::max(widest, std::fabs(x * near)), highest = std::max(highest, std::fabs(y * near));
    }
    const double zoom = std::min(across / 2.0 / widest, down / 2.0 / highest) * room;
    for (auto& place : places) place.x = across / 2.0 + place.x * zoom, place.y = down / 2.0 - place.y * zoom;
    Picture large(across, down);
    std::vector<double> nearest(static_cast<std::size_t>(across) * static_cast<std::size_t>(down));
    for (std::size_t t = 0; t < places.size(); t += 3) {
        const auto &a = places[t], &b = places[t + 1], &c = places[t + 2];
        const double area = (b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y);
        if (std::fabs(area) < 1e-6) continue;
        const int left = std::max(0, static_cast<int>(std::min({a.x, b.x, c.x}))), right = std::min(across - 1, static_cast<int>(std::max({a.x, b.x, c.x})));
        const int top = std::max(0, static_cast<int>(std::min({a.y, b.y, c.y}))), bottom = std::min(down - 1, static_cast<int>(std::max({a.y, b.y, c.y})));
        for (int y = top; y <= bottom; ++y)
            for (int x = left; x <= right; ++x) {
                const double px = x + 0.5 - a.x, py = y + 0.5 - a.y;
                const double of_b = (px * (c.y - a.y) - (c.x - a.x) * py) / area, of_c = ((b.x - a.x) * py - px * (b.y - a.y)) / area, of_a = 1 - of_b - of_c;
                if (of_a < 0 || of_b < 0 || of_c < 0) continue;
                const double near = of_a * a.near + of_b * b.near + of_c * c.near;
                auto& before = nearest[static_cast<std::size_t>(y) * static_cast<std::size_t>(across) + static_cast<std::size_t>(x)];
                if (near <= before) continue;
                double u = (of_a * a.u + of_b * b.u + of_c * c.u) / near, v = (of_a * a.v + of_b * b.v + of_c * c.v) / near;
                u = 1 - (u - std::floor(u)), v -= std::floor(v); // the picture is mirrored
                // Mixed from the four pixels around.
                const double tx = std::clamp(u * texture.width - 0.5, 0.0, texture.width - 1.001), ty = std::clamp(v * texture.height - 0.5, 0.0, texture.height - 1.001);
                const int ix = static_cast<int>(tx), iy = static_cast<int>(ty);
                const double fx = tx - ix, fy = ty - iy;
                double colour[4] = {};
                for (const auto& [dx, dy, weight] : {std::tuple{0, 0, (1 - fx) * (1 - fy)}, {1, 0, fx * (1 - fy)}, {0, 1, (1 - fx) * fy}, {1, 1, fx * fy}}) {
                    const auto* from = texture.at(ix + dx, iy + dy);
                    for (int k = 0; k < 3; ++k) colour[k] += from[k] * from[3] * weight;
                    colour[3] += from[3] * weight;
                }
                if (colour[3] < 128) continue;
                before = near;
                auto* to = large.at(x, y);
                for (int k = 0; k < 3; ++k) to[k] = static_cast<std::uint8_t>(std::min(colour[k] / colour[3] + 0.5, 255.0));
                to[3] = 255;
            }
    }
    return resized(large, width, height);
}
}
