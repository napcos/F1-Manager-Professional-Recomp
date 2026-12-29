// Makes a small file of pictures in plain colours and checks which of them
// shows where.
#include "scenery.hpp"

#include "recomp/backgrounds.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace {
constexpr int width = Scenery::game_width, height = Scenery::game_height;
using Numbers = std::vector<std::uint8_t>;

void word(std::string& out, std::uint32_t value, bool big = false) {
    for (int i = 0; i < 4; ++i) out += static_cast<char>(value >> (big ? 24 - 8 * i : 8 * i));
}
// A PNG file without compression. The reader does not check sums.
std::string png(int w, int h, int channels, const std::function<std::uint8_t(int, int, int)>& value) {
    std::string raw;
    for (int y = 0; y < h; ++y) {
        raw += '\0';
        for (int x = 0; x < w; ++x)
            for (int c = 0; c < channels; ++c) raw += static_cast<char>(value(x, y, c));
    }
    std::string packed = "\x78\x01";
    for (std::size_t at = 0; at < raw.size(); at += 65535) {
        const auto size = static_cast<std::uint32_t>(std::min<std::size_t>(65535, raw.size() - at));
        packed += at + size == raw.size() ? '\1' : '\0';
        for (const auto v : {size, ~size}) packed += static_cast<char>(v), packed += static_cast<char>(v >> 8);
        packed.append(raw, at, size);
    }
    word(packed, 0, true);
    std::string out = "\x89PNG\r\n\x1a\n";
    const auto part = [&out](const char* name, const std::string& bytes) {
        word(out, static_cast<std::uint32_t>(bytes.size()), true);
        out += name + bytes;
        word(out, 0, true);
    };
    std::string head;
    word(head, static_cast<std::uint32_t>(w), true);
    word(head, static_cast<std::uint32_t>(h), true);
    head += '\x08';
    head += channels == 3 ? '\x02' : '\0';
    head.append(3, '\0');
    part("IHDR", head);
    part("IDAT", packed);
    part("IEND", "");
    return out;
}
std::string plain(std::uint32_t colour) {
    return png(107, 60, 3, [colour](int, int, int c) { return static_cast<std::uint8_t>(colour >> (16 - 8 * c)); });
}

std::uint8_t noise(int seed, int x, int y) { return static_cast<std::uint8_t>(1 + (x * 7 + y * 13 + x * y % 31 * seed) % 180); }
bool in_panel(int x, int y) { return x >= 200 && x < 440 && y >= 150 && y < 350; }
constexpr int film_left = 20, film_top = 30, film_width = 100, film_height = 80;
bool in_film(int x, int y) { return x >= film_left && x < film_left + film_width && y >= film_top && y < film_top + film_height; }
}

int main() {
    std::vector<std::uint8_t> palette(768);
    for (std::size_t i = 0; i < 256; ++i)
        for (std::size_t c = 0; c < 3; ++c) palette[i * 3 + c] = static_cast<std::uint8_t>((i * 3 + c * 17) % 64);
    // A background, and a panel with a colour around it that is not part of it.
    // Then one that the game gives the team's colour, one that only the file
    // does, and one where the game paints in other shades of it. The last has a
    // large dark part, and white in the colour that the game makes black.
    constexpr std::size_t count = 6;
    Numbers pictures[count] = {Numbers(width * height), Numbers(width * height, 255), Numbers(width * height), Numbers(width * height), Numbers(width * height), Numbers(width * height)};
    std::string frames;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const auto at = static_cast<std::size_t>(y * width + x);
            pictures[0][at] = noise(1, x, y);
            pictures[2][at] = y < 40 ? 220 : noise(11, x + 3, y);
            pictures[3][at] = in_panel(x, y) ? 20 : noise(17, x, y + 6);
            pictures[4][at] = in_panel(x, y) ? 220 : noise(23, x + 1, y);
            pictures[5][at] = y < 200 ? 0 : y < 300 ? 255 : noise(29, x + 2, y);
            if (in_panel(x, y)) pictures[1][at] = noise(2, x + 5, y);
        }
    const auto frame = [](int number, int x, int y) { return noise(3 + number, x, y + 9); };

    const std::uint32_t arts[] = {0x204060, 0x902010, 0x10a030, 0xb0b000, 0x303030, 0x404040, 0x505050, 0x606060};
    std::string head, blobs;
    const std::size_t start = 8 + 4 + 8 + count * (8 + 8 + 4 + 8 + 16 + 256 + 768 + width * height) + 4 + 32 + 2 * 16;
    const auto add = [&](const std::string& blob) {
        word(head, static_cast<std::uint32_t>(start + blobs.size()));
        word(head, static_cast<std::uint32_t>(blob.size()));
        blobs += blob;
    };
    const auto none = [&](int count) {
        while (count--) word(head, 0);
    };
    head = "F1MHD002";
    word(head, count);
    add(std::string((width - 470) * 3 * 126 * 3 * 3, '\0')); // the icons
    for (std::size_t i = 0; i < count; ++i) {
        add(plain(arts[i < 2 ? i : i + 2]));
        // All of it in the team's darkest colour, or one between.
        if (i < 2 || i == 5) none(2);
        else add(png(107 * 2, 60, 1, [i](int x, int, int) { return static_cast<std::uint8_t>(i == 4 && x >= 107 ? 128 : 255); }));
        word(head, i == 3 ? 2 * 60 : 0); // a slightly different background may be around things
        none(2);
        for (const std::uint32_t edge : {i ? 0u : 500u, i ? 0u : 400u, i ? 0u : 540u, i ? 0u : 440u}) word(head, edge);
        for (int k = 0; k < 256; ++k) head += k == 255 && i != 5 ? '\0' : i % 2 == 0 && i && k >= 193 && k <= 250 ? static_cast<char>(i == 2 ? 2 : 3) : '\1';
        for (const auto v : palette) head += static_cast<char>(v * 255 / 63);
        head.append(pictures[i].begin(), pictures[i].end());
    }
    word(head, 1);
    for (const int v : {0, film_left, film_top, film_width, film_height, 2}) word(head, static_cast<std::uint32_t>(v));
    add(png(film_width, film_height * 2, 1, [&](int x, int y, int) { return frame(y / film_height, x, y % film_height); }));
    for (int i = 0; i < 2; ++i) add(plain(arts[2 + i])), none(2);
    if (head.size() != start) return 1;
    const auto file = std::filesystem::temp_directory_path() / "f1-scenery-test.dat";
    std::ofstream(file, std::ios::binary) << head << blobs;

    Scenery scenery(file);
    const Scenery::Place place{960, 720, 160};
    const Scenery::Share share = [](int count, const auto& work) {
        for (int i = 0; i < count; ++i) work(i);
    };
    std::vector<std::uint8_t> layer;
    Scenery::Rows rows{};
    const auto look = [&](const Numbers& pixels) { rows = scenery.look(pixels.data(), palette.data(), {}, place, share, layer); };
    // What is shown at a place of the game, with white for what it drew itself.
    const auto shown = [&](int x, int y) {
        std::vector<std::uint32_t> row(1280, 0xffffff);
        const int line = y * 3 / 2;
        scenery.blend(row.data(), line);
        return row[static_cast<std::size_t>(160 + x * 3 / 2)] & 0xffffff;
    };

    auto now = pictures[0];
    look(now);
    if (!scenery.found() || shown(300, 200) != arts[0] || shown(-100, 5) != arts[0] || shown(740, 470) != arts[0]) return 2;
    look(now);
    if (rows.first != rows.last) return 3;

    // Something of the game's own stays visible, but not where people move.
    for (int y = 0; y < 30; ++y)
        for (int x = 0; x < 30; ++x) now[static_cast<std::size_t>((y + 300) * width + x + 60)] = now[static_cast<std::size_t>((y + 405) * width + x + 505)] = 200;
    look(now);
    if (shown(75, 315) != 0xffffff || shown(520, 420) != arts[0] || shown(130, 315) != arts[0] || rows.first > 300 || rows.last < 330 || rows.first < 290 || rows.last > 340) return 4;

    // A panel in front, and still the sides of what is behind it.
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            if (in_panel(x, y)) now[static_cast<std::size_t>(y * width + x)] = pictures[1][static_cast<std::size_t>(y * width + x)];
    look(now);
    if (shown(300, 200) != arts[1] || shown(-100, 200) != arts[0] || shown(500, 200) != arts[0]) return 5;

    // The frames of a film.
    for (int i = 0; i < 2; ++i) {
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
                if (in_film(x, y)) now[static_cast<std::size_t>(y * width + x)] = frame(i, x - film_left, y - film_top);
        look(now);
        if (shown(70, 70) != arts[2 + i] || shown(140, 70) != arts[0] || rows.first > film_top || rows.last < film_top + film_height) return 6 + i;
    }

    // The team's colour: not yet what stands in for it in the file, then the
    // one the game gives, also where the game has none.
    look(pictures[3]);
    const auto at_first = shown(300, 200);
    look(pictures[2]);
    look(pictures[3]);
    if (!scenery.found() || shown(300, 200) != at_first) return 15;
    const auto before = palette;
    for (std::size_t i = 193; i <= 250; ++i) palette[i * 3] = 63, palette[i * 3 + 1] = palette[i * 3 + 2] = 0;
    look(pictures[2]);
    if (shown(300, 200) != 0xff0000) return 16;
    palette = before;
    look(pictures[3]);
    if (shown(300, 200) != 0xff0000 || shown(-100, 200) != 0xff0000) return 17;
    for (auto& v : palette) v /= 2;
    look(pictures[3]);
    if (const auto half = shown(300, 200) >> 16; half < 0x70 || half > 0x88) return 18;
    palette = before;

    // Something with a slightly darker piece of the background around it, and
    // a hole that shows such a piece too.
    auto person = pictures[3];
    for (int y = 200; y < 300; ++y)
        for (int x = 250; x < 390; ++x) {
            const bool body = x >= 290 && x < 350 && y >= 220 && y < 280, hole = x >= 310 && x < 330 && y >= 240 && y < 260;
            person[static_cast<std::size_t>(y * width + x)] = body && !hole ? 22 : 19;
        }
    look(person);
    const auto around = shown(220, 200);
    if (around == 0xffffff || shown(265, 250) != around || shown(300, 250) != 0xffffff || shown(320, 250) != 0xffffff) return 21;

    // Other shades of the team's colour make the large picture lighter or
    // darker, and anything else stays visible.
    for (std::size_t i = 193; i <= 250; ++i) palette[i * 3] = palette[i * 3 + 1] = palette[i * 3 + 2] = static_cast<std::uint8_t>(250 - i);
    auto car = pictures[4];
    look(car);
    const auto usual = shown(300, 200) & 255;
    const auto patch = [&car](int left, std::uint8_t value) {
        for (int y = 220; y < 260; ++y)
            for (int x = left; x < left + 40; ++x) car[static_cast<std::size_t>(y * width + x)] = value;
    };
    patch(220, 210), patch(280, 230), patch(340, 250), patch(390, 9);
    look(car);
    const auto lighter = shown(240, 240) & 255, darker = shown(300, 240) & 255;
    if (lighter < usual + 30 || lighter > usual + 50 || darker + 30 > usual || darker + 50 < usual) return 19;
    if (shown(300, 200) != (usual * 0x10101) || shown(360, 240) != 0xffffff || shown(410, 240) != 0xffffff || rows.first > 220 || rows.last < 260) return 20;
    palette = before;
    look(now);

    // Darker, as when the game fades.
    for (auto& v : palette) v /= 2;
    look(now);
    const auto dark = shown(500, 200);
    if ((dark & 255) < 0x28 || (dark & 255) > 0x34) return 8;

    // Not one of the pictures.
    std::fill(now.begin(), now.end(), std::uint8_t{17});
    look(now);
    if (scenery.found()) return 9;

    // Nor is an empty screen, whatever is dark in them.
    std::fill(now.begin(), now.end(), std::uint8_t{0});
    look(now);
    if (scenery.found()) return 25;
    palette = before;
    std::fill(palette.end() - 3, palette.end(), std::uint8_t{0});
    look(pictures[5]);
    if (!scenery.found() || shown(300, 100) != arts[7] || shown(-100, 250) != arts[7]) return 26;
    palette = before;

    // One that shares its middle with a picture, but not the sides.
    for (int y = 0; y < height; ++y)
        for (int x = 20; x < width - 20; ++x) now[static_cast<std::size_t>(y * width + x)] = pictures[0][static_cast<std::size_t>(y * width + x)];
    look(now);
    if (scenery.found()) return 10;

    // Unscaled, for the graphics card.
    Scenery other(file);
    other.leave_unscaled();
    look(pictures[0]);
    const auto expected = layer;
    other.look(pictures[0].data(), palette.data(), {}, place, share, layer);
    if (!other.found() || layer != expected) return 11;
    const auto layers = other.layers();
    if (!layers.behind || layers.front || layers.film || layers.icons || layers.behind->width != 107 || layers.behind->height != 60) return 12;
    const auto& colours = layers.behind->colours;
    if (colours.size() != 107 * 60 * 4 || colours[0] != 0x20 || colours[1] != 0x40 || colours[2] != 0x60) return 13;
    if (std::any_of(layers.visible, layers.visible + (width + 2 * place.wing_units()) * height, [](auto v) { return v != 0; })) return 14;

    // The player's own picture: its middle, in the shape of the screen. With
    // "squadra" it keeps the areas in the team's colour, if the size fits.
    const auto own = std::filesystem::temp_directory_path() / "f1-scenery-test";
    std::filesystem::remove_all(own);
    std::filesystem::create_directories(own);
    const auto save = [&](std::size_t number, bool team, const std::string& contents) {
        std::ofstream(own / recomp::OwnBackground::name(recomp::OwnBackground::checksum(pictures[number].data(), pictures[number].size()), team, false), std::ios::binary) << contents;
    };
    save(0, false, png(300, 60, 3, [](int x, int, int c) { return static_cast<std::uint8_t>(x < 90 || x >= 210 ? 255 : 10 + c); }));
    save(3, true, plain(0x123456));
    save(4, true, png(50, 28, 3, [](int, int, int c) { return static_cast<std::uint8_t>(70 + c); }));
    Scenery mine(file, own);
    palette = before;
    const auto with_mine = [&](const Numbers& pixels) {
        mine.look(pixels.data(), palette.data(), {}, place, share, layer);
        std::vector<std::uint32_t> row(1280, 0xffffff);
        mine.blend(row.data(), 300);
        return std::pair{row[2] & 0xffffff, row[640] & 0xffffff};
    };
    if (with_mine(pictures[0]) != std::pair{0x0a0b0cu, 0x0a0b0cu}) return 22;
    look(pictures[3]);
    if (const auto seen = with_mine(pictures[3]); seen.second == 0x123456 || seen.second == 0xffffff) return 23;
    if (with_mine(pictures[4]).second != 0x464748) return 24;
    std::filesystem::remove_all(own);
    std::filesystem::remove(file);
    std::puts("scenery: ok");
    return 0;
}
