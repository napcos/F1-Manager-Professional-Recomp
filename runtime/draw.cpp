#include "sprites.hpp"

#include "game.hpp"
#include "guest.hpp"
#include "state.hpp"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <list>
#include <map>
#include <stdexcept>
#include <tuple>

// What the game draws, see sprites.hpp.

namespace {
constexpr int screen_width = Scenery::game_width, screen_height = Scenery::game_height;
constexpr std::size_t most_drawn = 1500; // more than fit on any screen; older ones are forgotten

// The parts of the game's structure for an image that the functions use.
struct GuestSprite {
    std::uint32_t place; // in a picture of 640x480
    std::uint32_t unused1, width, height, unused2, frame, unused3[5], x, y, raw, unused4[5], shown, hidden_top, hidden_bottom, hidden_left, hidden_right, unused5, frames[1];
};
static_assert(offsetof(GuestSprite, width) == 8 && offsetof(GuestSprite, frame) == 0x14 && offsetof(GuestSprite, x) == 0x2c &&
              offsetof(GuestSprite, raw) == 0x34 && offsetof(GuestSprite, shown) == 0x4c && offsetof(GuestSprite, frames) == 0x64);
enum How : std::uint32_t { normal, coloured, clipped, solid, ahead, ready, part };

std::shared_ptr<SpriteArt> large;
using Key = std::tuple<std::uint64_t, int, int, int>; // checksum, x, y, colour
std::list<DrawnSprite> all;
std::map<Key, std::list<DrawnSprite>::iterator> places;
std::unordered_map<std::uint64_t, std::weak_ptr<const Sprite>> known;
std::shared_ptr<const std::vector<DrawnSprite>> latest;
std::uint32_t order = 0;

// The game also puts some images together elsewhere and copies the result to
// the picture. Those are here until then.
struct Ahead {
    const std::uint8_t* start; // of the image there
    int across;                // width of the place
    DrawnSprite drawn;         // without x and y
};
std::list<Ahead> elsewhere;
constexpr std::size_t most_elsewhere = 200;

std::shared_ptr<const Sprite> make_sprite(std::uint64_t checksum, int width, int height, bool is_solid, const std::vector<std::uint8_t>& pixels) {
    auto& before = known[checksum];
    if (auto sprite = before.lock()) return sprite;
    const auto* looks = large->find(checksum);
    if (!looks) return nullptr;
    auto sprite = std::make_shared<Sprite>();
    sprite->checksum = checksum, sprite->width = width, sprite->height = height, sprite->solid = is_solid, sprite->pixels = pixels, sprite->looks = looks;
    if (!is_solid)
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                const auto at = static_cast<std::uint32_t>(y * width + x);
                if (!pixels[at]) continue;
                const auto next = [&](bool inside, std::uint32_t other) {
                    if (inside && !pixels[other]) sprite->borders.push_back(at), sprite->borders.push_back(other);
                };
                next(x > 0, at - 1), next(x + 1 < width, at + 1), next(y > 0, at - static_cast<std::uint32_t>(width)), next(y + 1 < height, at + static_cast<std::uint32_t>(width));
            }
    before = sprite;
    return sprite;
}

void remember(DrawnSprite drawn) {
    const Key key{drawn.sprite->checksum, drawn.x, drawn.y, drawn.colour};
    if (const auto it = places.find(key); it != places.end()) all.erase(it->second), places.erase(it);
    drawn.order = ++order;
    all.push_back(std::move(drawn));
    places[key] = std::prev(all.end());
    if (all.size() > most_drawn) {
        const auto& oldest = all.front();
        places.erase({oldest.sprite->checksum, oldest.x, oldest.y, oldest.colour});
        all.pop_front();
    }
    latest = nullptr;
}
}

namespace {
std::vector<std::uint8_t> pixels; // of the image that the game draws now

void unpack(const std::uint8_t* from, std::size_t size, bool is_solid) {
    if (is_solid) {
        pixels.assign(from, from + size);
        return;
    }
    // Zero and a number is that many empty pixels, never more than the row has left.
    pixels.assign(size, 0);
    for (std::size_t at = 0; at < size;) {
        if (*from) pixels[at++] = *from++;
        else at += from[1] ? from[1] : 256, from += 2;
    }
}

// What is in the place of the image, or null if that is the image itself.
std::shared_ptr<std::vector<std::uint8_t>> look_behind(const std::uint8_t* start, int across, int width, int columns, int rows, bool is_solid, int colour) {
    auto behind = std::make_shared<std::vector<std::uint8_t>>(pixels.size());
    std::size_t already = 0, filled = 0;
    for (int v = 0; v < rows; ++v)
        for (int u = 0; u < columns; ++u) {
            const auto at = static_cast<std::size_t>(v * width + u);
            const auto there = (*behind)[at] = start[v * across + u];
            if (!is_solid && !pixels[at]) continue;
            ++filled;
            already += there == (colour < 0 ? pixels[at] : static_cast<std::uint8_t>(colour));
        }
    return already * 2 > filled ? nullptr : behind;
}

void put(std::uint8_t* start, int across, int width, int columns, int rows, bool is_solid, int colour) {
    for (int v = 0; v < rows; ++v) {
        auto* line = start + v * across;
        const auto* image = &pixels[static_cast<std::size_t>(v * width)];
        if (is_solid) std::memcpy(line, image, static_cast<std::size_t>(columns));
        else
            for (int u = 0; u < columns; ++u)
                if (image[u]) line[u] = colour < 0 ? image[u] : static_cast<std::uint8_t>(colour);
    }
}

// Puts the image into another place, as wide as "target".
void draw_ahead(std::uint8_t* start, const GuestSprite& sprite, const std::uint8_t* from, const GuestSprite& target) {
    const int width = static_cast<int>(sprite.width & 0xffff), height = static_cast<int>(sprite.height), across = static_cast<int>(target.width);
    if (width <= 0 || height <= 0) return;
    unpack(from, static_cast<std::size_t>(width) * static_cast<std::size_t>(height), false);
    if (const auto checksum = large ? SpriteArt::checksum(width, height, false, pixels) : 0; large && large->find(checksum) && width <= across) {
        const auto it = std::find_if(elsewhere.begin(), elsewhere.end(), [&](const Ahead& a) { return a.start == start && a.across == across && a.drawn.sprite->checksum == checksum; });
        std::shared_ptr<const std::vector<std::uint8_t>> behind = look_behind(start, across, width, width, height, false, -1);
        if (it != elsewhere.end()) {
            if (!behind) behind = it->drawn.behind;
            elsewhere.erase(it);
        }
        if (behind) {
            DrawnSprite drawn;
            drawn.sprite = make_sprite(checksum, width, height, false, pixels);
            drawn.behind = behind;
            elsewhere.push_back({start, across, std::move(drawn)});
            if (elsewhere.size() > most_elsewhere) elsewhere.pop_front();
        }
    }
    put(start, across, width, width, height, false, -1);
}

// Writes down the images in a place elsewhere that is now in the picture too.
void bring(const std::uint8_t* from, int width, int height, const GuestSprite& sprite) {
    for (const auto& a : elsewhere) {
        if (a.across != width || a.start < from || a.start >= from + width * height) continue;
        const auto& s = *a.drawn.sprite;
        const int at = static_cast<int>(a.start - from), u = at % width, v = at / width;
        DrawnSprite drawn = a.drawn;
        drawn.x = static_cast<int>(sprite.place % screen_width) + u, drawn.y = static_cast<int>(sprite.place / screen_width) + v;
        if (u + s.width > width || v + s.height > height || drawn.x + s.width > screen_width || drawn.y + s.height > screen_height) continue;
        std::size_t there = 0, filled = 0;
        for (int y = 0; y < s.height; ++y)
            for (int x = 0; x < s.width; ++x)
                if (const auto p = s.pixels[static_cast<std::size_t>(y * s.width + x)]) ++filled, there += a.start[y * width + x] == p;
        if (there * 2 > filled) remember(std::move(drawn));
    }
}

// Copies the place of "sprite" to where it belongs in the picture.
void draw_ready(const std::uint8_t* from, std::uint8_t* to, const GuestSprite& sprite) {
    const int width = static_cast<int>(sprite.width), height = static_cast<int>(sprite.height);
    const int columns = std::min(width, screen_width - static_cast<int>(sprite.x)), rows = std::min(height, screen_height - static_cast<int>(sprite.y));
    if (columns <= 0 || rows <= 0) return;
    for (int v = 0; v < rows; ++v) std::memcpy(to + sprite.place + v * screen_width, from + v * width, static_cast<std::size_t>(columns));
    if (sprite.place >= static_cast<std::uint32_t>(screen_width * screen_height)) return;
    bring(from, width, height, sprite);
}

// Writes down what comes at "start", which is x, y in the picture.
void write_down(const std::uint8_t* start, int x, int y, int width, int height, int columns, int rows, bool is_solid, int colour) {
    if (!large || x < 0 || y < 0 || x + columns > screen_width || y + rows > screen_height) return;
    const auto checksum = SpriteArt::checksum(width, height, is_solid, pixels);
    if (!large->find(checksum)) return;
    DrawnSprite drawn;
    drawn.sprite = make_sprite(checksum, width, height, is_solid, pixels);
    drawn.x = x, drawn.y = y, drawn.colour = colour;
    drawn.behind = look_behind(start, screen_width, width, columns, rows, is_solid, colour);
    if (!drawn.behind) {
        // Drawn over itself: what was behind it the first time still is. The
        // game's backgrounds also have some buttons already, which the large
        // image covers unless it is a letter or the like.
        if (const auto it = places.find({checksum, x, y, colour}); it != places.end()) {
            drawn.behind = it->second->behind;
        } else {
            const auto holes = is_solid ? 0 : std::count(pixels.begin(), pixels.end(), std::uint8_t{0});
            if (static_cast<std::size_t>(holes) * 5 > pixels.size() * 2) return;
            drawn.behind = std::make_shared<std::vector<std::uint8_t>>(pixels);
        }
    }
    remember(std::move(drawn));
}

// An image that is not packed, while it slides in or out.
void draw_part(std::uint8_t* start, const GuestSprite& sprite, const std::uint8_t* from) {
    const int width = static_cast<int>(sprite.width & 0xffff), height = static_cast<int>(sprite.height);
    const int left = static_cast<int>(sprite.hidden_left), top = static_cast<int>(sprite.hidden_top);
    const int columns = width - left - static_cast<int>(sprite.hidden_right), rows = height - top - static_cast<int>(sprite.hidden_bottom);
    if (columns <= 0 || rows <= 0) return;
    const bool is_solid = sprite.raw == 1;
    if (columns == width && rows == height) {
        unpack(from, static_cast<std::size_t>(width) * static_cast<std::size_t>(height), true);
        write_down(start, static_cast<int>(sprite.place % screen_width), static_cast<int>(sprite.place / screen_width), width, height, width, height, is_solid, -1);
        for (int v = 0; v < height; ++v)
            for (int u = 0; u < width; ++u)
                if (is_solid || from[v * width + u]) start[v * screen_width + u] = from[v * width + u];
        bring(from, width, height, sprite);
        return;
    }
    for (int v = 0; v < rows; ++v) {
        auto* line = start + v * screen_width;
        const auto* image = from + (v + top) * width + left;
        for (int u = 0; u < columns; ++u)
            if (is_solid || image[u]) line[u] = image[u];
    }
}
}

// In the place of the game's functions, with their arguments.
extern "C" void draw_sprite(std::uint32_t eax, std::uint32_t edx, std::uint32_t ebx, std::uint32_t how) {
    if (how == ready) {
        draw_ready(guest_pointer(eax), guest_pointer(edx), *guest_pointer<const GuestSprite>(ebx));
        return;
    }
    const auto& sprite = *guest_pointer<const GuestSprite>(edx);
    const auto* from = guest_pointer<const std::uint8_t>(guest_pointer<const GuestSprite>(edx)->frames[sprite.frame]);
    if (how == ahead) {
        draw_ahead(guest_pointer(eax), sprite, from, *guest_pointer<const GuestSprite>(ebx));
        return;
    }
    if (how == part) {
        if (sprite.shown) draw_part(guest_pointer(eax + sprite.place), sprite, from);
        return;
    }
    const int width = static_cast<int>(sprite.width & 0xffff), height = static_cast<int>(sprite.height);
    const bool is_solid = how == solid || (how == normal && sprite.raw);
    const int colour = how == coloured ? static_cast<int>(ebx & 255) : -1;
    auto* const start = guest_pointer(eax + sprite.place); // in a picture of 640x480
    if (width <= 0 || height <= 0) return;
    unpack(from, static_cast<std::size_t>(width) * static_cast<std::size_t>(height), is_solid);
    int columns = width, rows = height;
    if (how == clipped) {
        columns = std::clamp(screen_width - static_cast<int>(sprite.x), 0, width);
        rows = std::clamp(screen_height - static_cast<int>(sprite.y), 0, height);
    }

    if (sprite.place < static_cast<std::uint32_t>(screen_width * screen_height))
        write_down(start, static_cast<int>(sprite.place % screen_width), static_cast<int>(sprite.place / screen_width), width, height, columns, rows, is_solid, colour);
    put(start, screen_width, width, columns, rows, is_solid, colour);
}

extern "C" {
void guest_draw_normal();
void guest_draw_coloured();
void guest_draw_clipped();
void guest_draw_solid();
void guest_draw_ahead();
void guest_draw_ready();
void guest_draw_part();
}

void sprites::start(std::shared_ptr<SpriteArt> art) {
    large = std::move(art);
    // The converted functions begin with a jump to ours from now on. Nothing
    // moves, so games saved before still fit.
    const auto replace = [](std::uint8_t* function, void (*with)()) {
        const std::uint8_t jump[] = {0x41, 0xba, 0, 0, 0, 0, 0x41, 0xff, 0xe2}; // mov r10d, address; jmp r10
        std::memcpy(function, jump, sizeof jump);
        const auto address = guest_address(reinterpret_cast<const void*>(with));
        std::memcpy(function + 2, &address, sizeof address);
    };
    replace(game::draw_normal, guest_draw_normal);
    replace(game::draw_coloured, guest_draw_coloured);
    replace(game::draw_clipped, guest_draw_clipped);
    replace(game::draw_solid, guest_draw_solid);
    replace(game::draw_ahead, guest_draw_ahead);
    replace(game::draw_ahead_too, guest_draw_ahead);
    replace(game::draw_ready, guest_draw_ready);
    replace(game::draw_part, guest_draw_part);
}

std::shared_ptr<SpriteArt> sprites::art() { return large; }

std::shared_ptr<const std::vector<DrawnSprite>> sprites::drawn() {
    if (!latest) latest = std::make_shared<const std::vector<DrawnSprite>>(all.begin(), all.end());
    return latest;
}

void sprites::state(State& state) {
    if (state.loading()) {
        all.clear(), places.clear(), elsewhere.clear();
        latest = nullptr;
        if (state.at_end()) return; // saved by an older version
    }
    auto left = state.count(all.size());
    auto next = all.begin();
    for (; left; --left) {
        DrawnSprite drawn;
        std::int32_t numbers[6] = {};
        std::vector<std::uint8_t> pixels, behind;
        if (!state.loading()) {
            drawn = *next++;
            const auto& s = *drawn.sprite;
            const std::int32_t mine[] = {s.width, s.height, s.solid, drawn.x, drawn.y, drawn.colour};
            std::copy(std::begin(mine), std::end(mine), numbers);
            pixels = s.pixels, behind = *drawn.behind;
        }
        state.values(numbers);
        const auto size = static_cast<std::size_t>(std::max(numbers[0], 0)) * static_cast<std::size_t>(std::max(numbers[1], 0));
        if (size == 0 || size > static_cast<std::size_t>(screen_width * screen_height)) throw std::runtime_error("The saved state is damaged");
        pixels.resize(size), behind.resize(size);
        state.block(pixels.data(), size);
        state.block(behind.data(), size);
        if (!state.loading() || !large) continue;
        const bool is_solid = numbers[2] != 0;
        const auto checksum = SpriteArt::checksum(numbers[0], numbers[1], is_solid, pixels);
        if (!large->find(checksum)) continue;
        drawn.sprite = make_sprite(checksum, numbers[0], numbers[1], is_solid, pixels);
        drawn.behind = std::make_shared<std::vector<std::uint8_t>>(std::move(behind));
        drawn.x = std::clamp(numbers[3], 0, screen_width - 1), drawn.y = std::clamp(numbers[4], 0, screen_height - 1), drawn.colour = numbers[5];
        remember(std::move(drawn));
    }
}
