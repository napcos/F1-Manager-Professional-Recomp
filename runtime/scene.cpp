#include "scene.hpp"

#include "files.hpp"
#include "game.hpp"
#include "guest.hpp"
#include "recomp/large_images.hpp"
#include "variables.hpp"
#include "world.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <deque>
#include <map>
#include <string>
#include <tuple>

namespace {
using Texture = std::shared_ptr<const SceneTexture>;
constexpr int screen_width = 640, screen_height = 480;

// The game leaves out what is further away than this, so stands and trees would
// appear in front of the player's eyes. Its own distances are 150 to 450, by the
// level of detail; a whole circuit fits in the one here. The game gives it to
// each camera that it turns to. Both places are as far from the "sliders" in all editions.
constexpr std::int16_t far_away = 4000;
void look_far() {
    std::int16_t distance;
    auto* place = game::sliders - 0x3f8;
    std::memcpy(&distance, place, sizeof distance);
    if (distance != 150 && distance != 250 && distance != 350 && distance != 450) return;
    std::memcpy(place, &far_away, sizeof far_away);
}

// The game's camera, or null when there is none: what the 3D library has after
// its name, with the number of its kind at 4 and its aspect at 0x10. The game
// has a pointer to the thing that carries it, and the size of the view.
constexpr std::int32_t carrier = -0x2ce, view_size = -0x3e2; // from the sliders
constexpr std::uint32_t camera_in_carrier = 0x5c, kind_at = 4, aspect_at = 0x10;
constexpr std::uint8_t perspective = 4;
float wanted_aspect = 0;
bool world_wanted = false;

std::uint8_t* camera(float& usual_aspect) {
    std::uint32_t at;
    std::int16_t size[2];
    std::memcpy(&at, game::sliders + carrier, sizeof at);
    std::memcpy(size, game::sliders + view_size, sizeof size);
    if (!at || size[0] < 16 || size[1] < 16) return nullptr;
    std::memcpy(&at, guest_pointer(at + camera_in_carrier), sizeof at);
    if (!at || *guest_pointer(at + kind_at) != perspective) return nullptr;
    usual_aspect = static_cast<float>(size[0]) / static_cast<float>(size[1]);
    return guest_pointer(at);
}
void set_aspect(float aspect) {
    float usual = 0;
    auto* to = camera(usual);
    if (!to) return;
    if (aspect == 0) aspect = usual;
    std::memcpy(to + aspect_at, &aspect, sizeof aspect);
}
float aspect_now() {
    float usual = 0, now = 0;
    if (const auto* from = camera(usual)) std::memcpy(&now, from + aspect_at, sizeof now);
    return now > 0.1f && now < 20 ? now : usual;
}

// What the 3D library draws, in order of the numbers that "softizf.dll" gives
// its functions: with (T) a texture, (I) light that varies between the corners,
// (F) light of the first corner. All look at the distance. The size of the
// texture is part of the function, or it can be any (A).
enum Looks : std::uint8_t { textured = 1, lit = 2, flat = 4, any_size = 8 };
constexpr std::uint8_t T = textured, I = lit, F = lit | flat, A = textured | any_size;
constexpr std::uint8_t kinds[] = {
    0,                                                 // not a function for triangles
    I,                                                 // ZI
    T | I, T | F, T | I, T | F, T | I, T | F, T | I, T | F, T | I, T | F, // ZPTI: 1024, 128, 256, 32, 64 pixels wide
    T, T, T, T, T,                                     // ZPT
    A | I, T | I, T | F, T | I, T | F, T | I, T | F, T | I, T | F, T | I, T | F, A | F, // ZTID
    A | I, T | I, T | I, T | I, T | F, T | I, T | I, A | F, // ZTI
    A, T, T, T, T, T, T, T, T, T, T,                   // ZT
    F};                                                // Z
constexpr std::size_t kind_count = sizeof kinds;
static_assert(kind_count == 49);

// The library's description of a picture in memory.
struct Pixelmap {
    std::uint32_t base, selector, row, width, height, unused1, unused2, size, unused3[2], type;
};
// What it draws with and on, at this distance from the driver's data.
constexpr std::uint32_t work_offset = 0x470;
struct WorkArea {
    Pixelmap colours, unused, depth, texture, shades;
};
// Its corners of triangles: flags, then numbers.
struct GuestCorner {
    std::uint32_t flags;
    float x, y, z, w, screen_x, screen_y, screen_z, u, v, light;
};
const WorkArea* work = nullptr;

// How each function of the library begins: it saves ebp, esi, edi and ebx.
// guest_triangle does the same, so its jump can take the place of this.
constexpr std::uint8_t beginning[] = {0x67, 0x45, 0x8d, 0x5b, 0xfc, 0x67, 0x41, 0x89, 0x2b, 0x44, 0x89, 0xdd, 0x67, 0x45, 0x8d, 0x5b,
                                      0xf4, 0x67, 0x41, 0x89, 0x33, 0x67, 0x41, 0x89, 0x7b, 0x04, 0x67, 0x41, 0x89, 0x5b, 0x08};

std::uint32_t number(const std::vector<std::uint8_t>& from, std::size_t at, bool highest_first = false) {
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < 4; ++i) value |= std::uint32_t{from[at + i]} << 8 * (highest_first ? 3 - i : i);
    return value;
}

// All textures of 3D.RSC. The game keeps every second pixel of every second
// row only, so a texture in its memory is looked up here to get all of them.
class Library {
public:
    void read(Files& files) {
        int handle = 0;
        std::uint32_t done = 0;
        const std::uint32_t size = files.size("/3D.RSC");
        if (!size || files.open("/3D.RSC", false, handle) != 0) return;
        std::vector<std::uint8_t> file(size);
        files.read(handle, file.data(), size, done);
        files.close(handle);
        // u32 number of entries, u32, then for each u32 offset, u32 size, two bytes, name.
        constexpr std::size_t entry = 24, name_at = 10;
        if (done != size || size < 8 || (size - 8) / entry < number(file, 0)) return;
        for (std::size_t i = 0; i < number(file, 0); ++i) {
            const auto at = 8 + i * entry;
            const std::string name(reinterpret_cast<const char*>(&file[at + name_at]), strnlen(reinterpret_cast<const char*>(&file[at + name_at]), entry - name_at));
            if (name.size() < 3 || name.compare(name.size() - 2, 2, ".8") != 0) continue;
            add(file, number(file, at), number(file, at + 4), name[0] == 'S' && name.size() > 5 && name[1] >= '0' && name[1] <= '9');
        }
    }

    // A texture as the game has it.
    Texture find(int width, int height, const std::uint8_t* pixels, int row) const {
        auto own = std::make_shared<SceneTexture>();
        own->width = width, own->height = height;
        for (int y = 0; y < height; ++y) own->numbers.insert(own->numbers.end(), pixels + y * row, pixels + y * row + width);
        own->checksum = checksum(*own);
        const auto it = known_.find(own->checksum);
        if (it != known_.end()) return it->second;
        const auto dark = darkened(*own);
        return dark ? dark : own;
    }

    const std::vector<Texture>& skies() const { return skies_; }

private:
    std::map<std::uint64_t, Texture> known_; // by the checksums of all their sizes
    std::vector<Texture> skies_;
    struct Small {
        std::vector<std::uint8_t> numbers;
        Texture whole;
    };
    std::map<std::pair<int, int>, std::vector<Small>> small_; // by their size

    // The whole texture of one with other numbers, or null.
    Texture darkened(const SceneTexture& seen) const {
        const auto it = small_.find({seen.width, seen.height});
        if (it == small_.end()) return nullptr;
        const auto colours = [](const std::vector<std::uint8_t>& numbers) {
            std::array<bool, 256> has{};
            for (const auto n : numbers) has[n] = true;
            return static_cast<std::size_t>(std::count(has.begin(), has.end(), true));
        };
        // Some become the same, but one with hardly any left could be made of each texture.
        const auto left = colours(seen.numbers);
        for (const auto& small : it->second) {
            std::array<int, 256> now;
            now.fill(-1);
            std::size_t i = 0;
            for (; i < small.numbers.size(); ++i) {
                auto& n = now[small.numbers[i]];
                if (n >= 0 && n != seen.numbers[i]) break;
                n = seen.numbers[i];
            }
            if (i < small.numbers.size() || left < 3 || left * 4 < colours(small.numbers)) continue;
            auto texture = std::make_shared<SceneTexture>();
            texture->width = small.whole->width, texture->height = small.whole->height;
            texture->brighter = small.whole;
            for (int n = 0; n < 256; ++n) // those that the small one lacks are like their neighbours
                for (int far = 0, found = 0; far < 256 && !found; ++far)
                    for (const int other : {n - far, n + far})
                        if (other >= 0 && other < 256 && now[static_cast<std::size_t>(other)] >= 0 && !found) texture->darker[static_cast<std::size_t>(n)] = static_cast<std::uint8_t>(now[static_cast<std::size_t>(other)]), found = 1;
            if (now[0] < 0) texture->darker[0] = 0;
            texture->numbers.reserve(small.whole->numbers.size());
            for (const auto n : small.whole->numbers) texture->numbers.push_back(texture->darker[n]);
            texture->checksum = checksum(*texture);
            return texture;
        }
        return nullptr;
    }

    static std::uint64_t checksum(const SceneTexture& texture) {
        return recomp::LargeImages::checksum(texture.width, texture.height, true, texture.numbers.data(), texture.numbers.size());
    }

    void add(const std::vector<std::uint8_t>& file, std::size_t at, std::size_t size, bool sky) {
        // Parts with u32 kind and u32 size, highest byte first: 3 has the size of the texture, 33 its pixels.
        if (at > file.size() || size > file.size() - at) return;
        const auto end = at + size;
        auto texture = std::make_shared<SceneTexture>();
        std::size_t row = 0;
        while (end - at >= 8) {
            const auto kind = number(file, at, true), length = number(file, at + 4, true);
            at += 8;
            if (length > end - at) return;
            if (kind == 3 && length >= 7) {
                const auto two = [&](std::size_t offset) { return file[at + offset] << 8 | file[at + offset + 1]; };
                row = static_cast<std::size_t>(two(1)), texture->width = two(3), texture->height = two(5);
            } else if (kind == 33 && row) {
                const auto width = static_cast<std::size_t>(texture->width), height = static_cast<std::size_t>(texture->height);
                if (width > row || length < 8 + row * height) return;
                for (std::size_t y = 0; y < height; ++y) {
                    const auto from = file.begin() + static_cast<std::ptrdiff_t>(at + 8 + y * row);
                    texture->numbers.insert(texture->numbers.end(), from, from + static_cast<std::ptrdiff_t>(width));
                }
                break;
            }
            at += length;
        }
        if (texture->numbers.empty()) return;
        texture->checksum = checksum(*texture);
        if (sky) {
            skies_.push_back(texture);
            return;
        }
        known_[texture->checksum] = texture;
        for (const int step : {2, 4}) {
            SceneTexture small;
            small.width = (texture->width + step - 1) / step, small.height = (texture->height + step - 1) / step;
            for (int y = 0; y < texture->height; y += step)
                for (int x = 0; x < texture->width; x += step) small.numbers.push_back(texture->numbers[static_cast<std::size_t>(y * texture->width + x)]);
            known_.emplace(checksum(small), texture);
            small_[{small.width, small.height}].push_back({std::move(small.numbers), texture});
        }
    }
};
Files* files = nullptr;
std::unique_ptr<Library> library; // read when the first triangle comes

// Which texture is at an address. The game may put another one there later.
struct InMemory {
    Texture texture;
    std::uint64_t sample;
    unsigned checked; // for which scene
};
std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>, InMemory> in_memory;

std::uint64_t sample(const Pixelmap& map) {
    std::uint64_t sum = 0xcbf29ce484222325;
    const auto* pixels = guest_pointer(map.base);
    const std::uint32_t size = map.row * map.height, step = size / 251 + 1;
    for (std::uint32_t i = 0; i < size; i += step) sum = (sum ^ pixels[i]) * 0x100000001b3;
    return sum;
}

unsigned scene_number = 0;
std::shared_ptr<Scene> next;  // the triangles so far
std::uint32_t last_base = 0;  // of the texture of the last one
bool finished = false;        // whether the game may already show it
std::vector<std::uint16_t> last_depth; // some distances when it was finished
std::deque<std::shared_ptr<const Scene>> recent;
constexpr std::size_t most_recent = 3;

bool usable(const Pixelmap& map, int bytes) {
    return map.base && map.width >= 16 && map.width <= screen_width && map.height >= 16 && map.height <= screen_height && map.row >= map.width * static_cast<std::uint32_t>(bytes);
}

std::vector<std::uint16_t> some_depth() {
    std::vector<std::uint16_t> some;
    const auto& map = work->depth;
    for (std::uint32_t y = 3; y < map.height; y += 8)
        for (std::uint32_t x = 3; x < map.width; x += 16) some.push_back(guest_pointer<std::uint16_t>(map.base + y * map.row)[x]);
    return some;
}

Texture texture_of(const Pixelmap& map) {
    if (!map.base || !map.width || map.width > 4096 || !map.height || map.height > 4096 || map.row < map.width || map.row > 8192) return nullptr;
    auto& known = in_memory[{map.base, map.width, map.height}];
    if (known.texture && known.checked == scene_number) return known.texture;
    known.checked = scene_number;
    const auto now = sample(map);
    if (known.texture && known.sample == now) return known.texture;
    if (!library) library = std::make_unique<Library>(), library->read(*files);
    known.sample = now;
    known.texture = library->find(static_cast<int>(map.width), static_cast<int>(map.height), guest_pointer(map.base), static_cast<int>(map.row));
    return known.texture;
}

// The world as it is while the game draws a view.
std::shared_ptr<const World> world_now() {
    std::uint32_t at;
    std::memcpy(&at, game::sliders + carrier, sizeof at);
    constexpr std::uint32_t weather = 0x27477c; // in the Italian F1.EXE
    return world::read(at, variables::get(weather), [](std::uint32_t pixels, std::uint32_t row, std::uint32_t width, std::uint32_t height) {
        Pixelmap map{};
        map.base = pixels, map.row = row, map.width = width, map.height = height;
        return texture_of(map);
    });
}

// The sky

constexpr std::uint16_t nothing = 0xffff; // the distance where no triangle is
Texture last_sky;
int last_sky_row = 0, last_sky_x = 0, last_sky_y = 0;
std::uint8_t last_below_sky = 0;

void find_sky(Scene& scene) {
    const auto width = static_cast<std::size_t>(scene.width), height = static_cast<std::size_t>(scene.height);
    const auto free = [&](std::size_t x, std::size_t y) { return guest_pointer<std::uint16_t>(work->depth.base + static_cast<std::uint32_t>(y) * work->depth.row)[x] == nothing; };
    // A piece of it that is not all of one colour.
    constexpr std::size_t length = 24;
    const std::uint8_t* piece = nullptr;
    std::size_t piece_x = 0, piece_y = 0;
    for (std::size_t y = 0; y < height && !piece; y += 3) {
        for (std::size_t x = 0; x + length <= width && !piece; x += length / 2) {
            const auto* start = &scene.numbers[y * width + x];
            bool good = true;
            unsigned changes = 0;
            for (std::size_t i = 0; i < length && good; ++i) good = free(x + i, y), changes += i && start[i] != start[i - 1];
            if (good && changes >= length / 3) piece = start, piece_x = x, piece_y = y;
        }
    }
    if (!piece) { // hardly any: about where it was
        scene.sky = last_sky, scene.sky_x = last_sky_x, scene.sky_y = last_sky_y;
        return;
    }

    const auto at = [](const SceneTexture& sky, int x, int y) { return sky.numbers[static_cast<std::size_t>(y * sky.width + (x % sky.width + sky.width) % sky.width)]; };
    // How much of the view agrees with this place of a sky.
    const auto agrees = [&](const SceneTexture& sky, int left, int top) {
        int all = 0, same = 0;
        for (int y = 1; y < scene.height; y += 3)
            for (int x = 1; x < scene.width; x += 5) {
                if (!free(static_cast<std::size_t>(x), static_cast<std::size_t>(y)) || y + top < 0 || y + top >= sky.height) continue;
                ++all, same += at(sky, x + left, y + top) == scene.numbers[static_cast<std::size_t>(y * scene.width + x)];
            }
        return all ? static_cast<float>(same) / static_cast<float>(all) : 0.0f;
    };
    float best = 0.9f; // a mouse pointer or the like may be in front
    const auto look_in = [&](const Texture& sky, bool everywhere) {
        const auto sky_width = static_cast<std::size_t>(sky->width);
        std::vector<std::uint8_t> row(sky_width + length);
        for (int step = 0; step < 2 * sky->height; ++step) {
            const int y = last_sky_row + (step & 1 ? -(step + 1) / 2 : step / 2); // the nearest ones first
            if (y < 0 || y >= sky->height) continue;
            const auto from = sky->numbers.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(y) * sky_width);
            std::copy_n(from, sky_width, row.begin());
            std::copy_n(from, length, row.begin() + static_cast<std::ptrdiff_t>(sky_width));
            for (auto it = row.begin();; ++it) {
                it = std::search(it, row.end(), piece, piece + length);
                if (it == row.end()) break;
                const int left = static_cast<int>(it - row.begin()) - static_cast<int>(piece_x), top = y - static_cast<int>(piece_y);
                const float good = agrees(*sky, left, top);
                if (good <= best) continue;
                best = good;
                scene.sky = sky, scene.sky_x = (left + sky->width) % sky->width, scene.sky_y = top;
                last_sky = sky, last_sky_row = y, last_sky_x = scene.sky_x, last_sky_y = top;
                if (!everywhere) return;
            }
        }
    };
    if (last_sky) look_in(last_sky, false);
    if (scene.sky || !library) return;
    // Some circuits have the same clouds, so all of them are compared.
    static unsigned last_search = 0;
    if (last_search && scene_number - last_search < 50) return; // it takes a moment
    last_search = scene_number;
    for (const auto& sky : library->skies()) look_in(sky, true);
}
}

extern "C" {
void guest_triangle();
std::uint32_t triangle_functions[kind_count]; // where they go on after "beginning"

void record_triangle(std::uint32_t kind, std::uint32_t arguments) {
    if (kind == 0 || kind >= kind_count || !usable(work->colours, 1) || !usable(work->depth, 2)) return;
    // The game may still be at the last view although the picture changed
    // meanwhile. A new one begins with an empty map of distances.
    if (finished && some_depth() != last_depth) next = nullptr;
    finished = false;
    if (!next || next->width != static_cast<int>(work->colours.width) || next->height != static_cast<int>(work->colours.height)) {
        next = std::make_shared<Scene>();
        next->width = static_cast<int>(work->colours.width), next->height = static_cast<int>(work->colours.height);
        next->aspect = aspect_now();
        if (next->aspect == 0) next->aspect = static_cast<float>(next->width) / static_cast<float>(next->height);
        if (!recent.empty()) next->corners.reserve(recent.back()->corners.size() + 1000);
        ++scene_number;
        last_base = 0;
        if (world_wanted) next->world = world_now();
    } else if (next.use_count() > 1) {
        next = std::make_shared<Scene>(*next); // the other one is being shown
    }
    auto& scene = *next;
    const auto looks = kinds[kind];
    const auto& map = work->texture;
    const std::uint32_t base = looks & textured ? map.base : 0;
    if (scene.runs.empty() || base != last_base) {
        auto texture = base ? texture_of(map) : nullptr;
        if (base && !texture) return;
        if (scene.runs.empty() || scene.runs.back().texture != texture)
            scene.runs.push_back({std::move(texture), static_cast<std::uint32_t>(scene.corners.size()), 0});
        last_base = base;
    }
    if (looks & lit && looks & textured && scene.shades.empty() && work->shades.base && work->shades.row == 256 && work->shades.height <= 256)
        scene.shades.assign(guest_pointer(work->shades.base), guest_pointer(work->shades.base) + 256 * work->shades.height);
    const auto* corners = guest_pointer<const std::uint32_t>(arguments) + 1;
    const float light = guest_pointer<const GuestCorner>(corners[0])->light;
    const float across = looks & any_size ? 1 : static_cast<float>(map.width), down = looks & any_size ? 1 : static_cast<float>(map.height);
    for (int i = 0; i < 3; ++i) {
        const auto& from = *guest_pointer<const GuestCorner>(corners[i]);
        Scene::Corner to{from.screen_x - 0.5f, from.screen_y - 0.5f, from.w, 0, 0, -1};
        const float shade = looks & flat ? light : from.light;
        if (!base) to.u = shade;
        else to.u = from.u / across, to.v = from.v / down, to.light = looks & lit ? shade : -1;
        scene.corners.push_back(to);
    }
    scene.runs.back().count += 3;
}
}

void scene::start(Files& where) {
    files = &where;
    struct Address {
        std::uint32_t loaded, converted;
    };
    struct Driver { // as in installer/link_drivers.cpp
        char name[16];
        std::uint32_t exports, imports, data, data_size;
    };
    const auto* driver = reinterpret_cast<const Driver*>(game::drivers);
    while (driver->name[0] && std::strcmp(driver->name, "softizf.dll") != 0)
        driver = reinterpret_cast<const Driver*>(reinterpret_cast<const Address*>(driver + 1) + driver->exports + driver->imports);
    if (driver->exports != kind_count || driver->data_size < work_offset + sizeof(WorkArea)) return;
    const auto* functions = reinterpret_cast<const Address*>(driver + 1);
    for (std::size_t i = 1; i < kind_count; ++i)
        if (std::memcmp(guest_pointer(functions[i].converted), beginning, sizeof beginning) != 0) return;
    work = guest_pointer<const WorkArea>(driver->data + work_offset);
    const auto to = guest_address(reinterpret_cast<const void*>(guest_triangle));
    for (std::uint32_t i = 1; i < kind_count; ++i) {
        triangle_functions[i] = functions[i].converted + static_cast<std::uint32_t>(sizeof beginning);
        // Nothing moves and nothing of ours gets into the game's memory, so games saved before still fit.
        std::uint8_t jump[] = {0x41, 0xb9, 0, 0, 0, 0, 0x41, 0xba, 0, 0, 0, 0, 0x41, 0xff, 0xe2}; // mov r9d, number; mov r10d, address; jmp r10
        std::memcpy(jump + 2, &i, sizeof i);
        std::memcpy(jump + 8, &to, sizeof to);
        std::memcpy(guest_pointer(functions[i].converted), jump, sizeof jump);
    }
}

unsigned scene::drawn() { return scene_number; }
void scene::widen(float aspect) { wanted_aspect = aspect; }
void scene::with_world(bool wanted) { world_wanted = wanted; }
void scene::narrow() { set_aspect(0); }
void scene::camera_chosen() { set_aspect(wanted_aspect); }

void scene::finish() {
    look_far();
    set_aspect(wanted_aspect);
    if (!next || finished || !usable(work->colours, 1) || !usable(work->depth, 2) || next->width != static_cast<int>(work->colours.width) ||
        next->height != static_cast<int>(work->colours.height))
        return;
    finished = true;
    last_depth = some_depth();
    auto& scene = *next;
    scene.numbers.clear();
    for (int y = 0; y < scene.height; ++y) {
        const auto* row = guest_pointer(work->colours.base + static_cast<std::uint32_t>(y) * work->colours.row);
        scene.numbers.insert(scene.numbers.end(), row, row + scene.width);
    }
    find_sky(scene);
    if (scene.sky) {
        const auto y = static_cast<std::size_t>(std::max(scene.sky->height - scene.sky_y, 0));
        for (std::size_t x = 0; x < static_cast<std::size_t>(scene.width) && y < static_cast<std::size_t>(scene.height); ++x)
            if (guest_pointer<std::uint16_t>(work->depth.base + static_cast<std::uint32_t>(y) * work->depth.row)[x] == nothing) {
                last_below_sky = scene.numbers[y * static_cast<std::size_t>(scene.width) + x];
                break;
            }
        scene.below_sky = last_below_sky;
    }
    if (!recent.empty() && recent.back() == next) return;
    recent.push_back(next);
    if (recent.size() > most_recent) recent.pop_front();
}

ShownScene scene::find(const std::uint8_t* numbers) {
    static int last_left = 0, last_top = 0;
    ShownScene shown;
    const auto matches = [&](const Scene& scene, int left, int top) {
        if (left < 0 || top < 0 || left + scene.width > screen_width || top + scene.height > screen_height) return 0.0f;
        int all = 0, same = 0;
        for (int y = 2; y < scene.height; y += 7)
            for (int x = 1; x < scene.width; x += 3)
                ++all, same += numbers[(top + y) * screen_width + left + x] == scene.numbers[static_cast<std::size_t>(y * scene.width + x)];
        return static_cast<float>(same) / static_cast<float>(all);
    };
    float best = 0.6f;
    const auto consider = [&](const std::shared_ptr<const Scene>& scene, int left, int top) {
        const float good = matches(*scene, left, top);
        if (good <= best) return;
        best = shown.same = good, shown.scene = scene, shown.left = left, shown.top = top;
    };
    for (auto it = recent.rbegin(); it != recent.rend(); ++it) consider(*it, last_left, last_top);
    // Elsewhere, at a row in the middle that has some different colours.
    if (!shown.scene) {
        for (auto it = recent.rbegin(); it != recent.rend() && !shown.scene; ++it) {
            const auto& scene = **it;
            constexpr int length = 32;
            for (const int part : {3, 5, 7}) {
                const auto* piece = &scene.numbers[static_cast<std::size_t>(scene.height * part / 8 * scene.width + scene.width / 2)];
                if (std::equal(piece + 1, piece + length, piece)) continue;
                const auto* end = numbers + screen_width * screen_height;
                const auto* found = std::search(numbers, end, piece, piece + length);
                if (found == end) continue;
                const int place = static_cast<int>(found - numbers);
                consider(*it, place % screen_width - scene.width / 2, place / screen_width - scene.height * part / 8);
                break;
            }
        }
    }
    if (shown.scene) last_left = shown.left, last_top = shown.top;
    return shown;
}

std::vector<std::uint8_t> scene::visible(const ShownScene& shown, const std::uint8_t* numbers) {
    const auto& scene = *shown.scene;
    // Something in front may have some pixels of the same colour by chance.
    std::vector<std::uint8_t> same(static_cast<std::size_t>(screen_width * screen_height));
    for (int y = 0; y < scene.height; ++y)
        for (int x = 0; x < scene.width; ++x) {
            const auto at = static_cast<std::size_t>((shown.top + y) * screen_width + shown.left + x);
            same[at] = numbers[at] == scene.numbers[static_cast<std::size_t>(y * scene.width + x)];
        }
    std::vector<std::uint8_t> visible(same.size());
    for (int y = 0; y < scene.height; ++y)
        for (int x = 0; x < scene.width; ++x) {
            const auto at = static_cast<std::size_t>((shown.top + y) * screen_width + shown.left + x);
            if (!same[at]) continue;
            int around = 0, count = 0;
            for (int v = std::max(y - 1, 0); v <= std::min(y + 1, scene.height - 1); ++v)
                for (int u = std::max(x - 1, 0); u <= std::min(x + 1, scene.width - 1); ++u)
                    ++count, around += same[static_cast<std::size_t>((shown.top + v) * screen_width + shown.left + u)];
            if (around * 2 > count) visible[at] = 255;
        }
    return visible;
}
