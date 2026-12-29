#include "sprites.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <optional>

#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif

namespace {
constexpr int screen_width = Scenery::game_width, screen_height = Scenery::game_height;
constexpr int first_team_colour = 193, last_team_colour = 250; // as in scenery.cpp

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) { return (hash ^ value) * 0x100000001b3; }
constexpr std::uint64_t empty_hash = 0xcbf29ce484222325;
}

// The file

SpriteArt::SpriteArt(const std::filesystem::path& file, const std::filesystem::path& own) {
    std::vector<std::filesystem::path> mine;
    std::error_code error;
    if (!own.empty())
        for (std::filesystem::directory_iterator it(own, error), end; !error && it != end; it.increment(error))
            if (it->path().extension() == ".dat") mine.push_back(it->path());
    std::sort(mine.begin(), mine.end());
    for (const auto& one : mine) add(one);
    add(file);
    pixels_.resize(arts_.size());
}

void SpriteArt::add(const std::filesystem::path& file) {
    // Older programs do not look at the end of f1-hd.dat, and older files have
    // nothing for us there.
    using recomp::LargeImages;
    std::ifstream in(file, std::ios::binary);
    std::uint32_t start = 0, arts = 0, count = 0;
    char found[sizeof LargeImages::mark];
    in.seekg(-12, std::ios::end);
    in.read(reinterpret_cast<char*>(&start), sizeof start);
    if (!in.read(found, sizeof found) || std::memcmp(found, LargeImages::mark, sizeof found) != 0) return;
    in.seekg(start);
    in.read(reinterpret_cast<char*>(&arts), sizeof arts);
    in.read(reinterpret_cast<char*>(&count), sizeof count);
    if (!in || arts > 0xffff - arts_.size() || count > 1000000) return;
    std::vector<std::array<Part, 2>> parts(arts);
    if (arts) in.read(reinterpret_cast<char*>(parts.data()), static_cast<std::streamsize>(arts * sizeof parts[0]));
    std::vector<std::pair<std::uint64_t, Look>> looks(count);
    for (auto& [checksum, look] : looks) {
        in.read(reinterpret_cast<char*>(&checksum), sizeof checksum);
        in.read(reinterpret_cast<char*>(&look), sizeof look);
        if (!in || look.art >= arts || look.samples > 4) return;
    }
    for (auto& [checksum, look] : looks) {
        look.art = static_cast<std::uint16_t>(look.art + arts_.size());
        looks_[checksum].push_back(look);
    }
    for (const auto& part : parts) arts_.push_back({part, files_.size()});
    files_.push_back(file);
}

const std::vector<SpriteArt::Look>* SpriteArt::find(std::uint64_t checksum) const {
    const auto it = looks_.find(checksum);
    return it == looks_.end() ? nullptr : &it->second;
}

const SpriteArt::Pixels& SpriteArt::pixels(std::uint16_t art) {
    auto& result = pixels_[art];
    if (!result) result = std::make_unique<Pixels>(read(art));
    return *result;
}

SpriteArt::Pixels SpriteArt::read(std::uint16_t art) const {
    Pixels result;
    const auto& parts = arts_[art].parts;
    std::ifstream in(files_[arts_[art].file], std::ios::binary);
    const auto read = [&](const Part& part, int channels, std::vector<std::uint8_t>& to) {
        std::vector<std::uint8_t> bytes(std::min<std::uint32_t>(part.size, 64u << 20));
        in.seekg(part.offset);
        int width = 0, height = 0, stored = 0;
        if (bytes.empty() || !in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) return false;
        const std::unique_ptr<stbi_uc, void (*)(void*)> image(
            stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height, &stored, channels), stbi_image_free);
        if (!image || (result.width && (width != result.width || height != result.height))) return false;
        result.width = width, result.height = height;
        to.assign(image.get(), image.get() + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * static_cast<std::size_t>(channels));
        return true;
    };
    if (!read(parts[0], 4, result.colours)) result = {};
    else if (parts[1].size && !read(parts[1], 2, result.team)) result.team.clear();
    return result;
}

// Finding them in the picture

namespace {
// The game also moves its mouse pointer by itself, without a function that we
// know, so it can be elsewhere than where it was last drawn. Looks for it at the
// mouse. What is behind it is unknown: that becomes like what is next to it.
std::optional<DrawnSprite> find_pointer(const std::vector<std::uint8_t>& numbers, const Scenery::Pointer& pointer, const std::vector<DrawnSprite>& drawn) {
    const auto last = std::find_if(drawn.rbegin(), drawn.rend(), [](const DrawnSprite& d) { return d.sprite->looks->front().flags & recomp::LargeImages::pointer; });
    if (last == drawn.rend() || last->colour >= 0) return std::nullopt;
    const auto& s = *last->sprite;
    const auto is_at = [&](int x, int y) {
        if (x < 0 || y < 0 || x >= screen_width || y >= screen_height) return false;
        for (int v = 0; v < std::min(s.height, screen_height - y); ++v)
            for (int u = 0; u < std::min(s.width, screen_width - x); ++u)
                if (const auto pixel = s.pixels[static_cast<std::size_t>(v * s.width + u)]; pixel && numbers[static_cast<std::size_t>((y + v) * screen_width + x + u)] != pixel) return false;
        return true;
    };
    if (is_at(last->x, last->y)) return std::nullopt; // no need to
    constexpr int far = 12;
    for (int y = pointer.y - far; y <= pointer.y + far; ++y)
        for (int x = pointer.x - far; x <= pointer.x + far; ++x) {
            if (!is_at(x, y)) continue;
            auto found = *last;
            found.x = x, found.y = y;
            auto behind = std::make_shared<std::vector<std::uint8_t>>(s.pixels.size());
            const int columns = std::min(s.width, screen_width - x);
            for (int v = 0; v < std::min(s.height, screen_height - y); ++v) {
                const auto* const line = &numbers[static_cast<std::size_t>((y + v) * screen_width)];
                const auto* const image = &s.pixels[static_cast<std::size_t>(v * s.width)];
                for (int u = 0; u < columns; ++u) {
                    int left = u, right = u;
                    while (left >= 0 && image[left]) --left;
                    while (right < columns && image[right]) ++right;
                    const bool to_left = x + left >= 0 && (u - left <= right - u || x + right >= screen_width);
                    (*behind)[static_cast<std::size_t>(v * s.width + u)] = line[x + (to_left ? left : std::min(right, screen_width - 1 - x))];
                }
            }
            found.behind = std::move(behind);
            return found;
        }
    return std::nullopt;
}
}

void SpriteLayer::look(std::vector<std::uint8_t>& numbers, const std::uint8_t* palette, const Scenery::Pointer& pointer,
                       const std::shared_ptr<const std::vector<DrawnSprite>>& drawn) {
    std::vector<Shown> shown;
    for (std::size_t i = 0; i < 256; ++i)
        for (std::size_t c = 0; c < 3; ++c) palette_[i][c] = static_cast<float>(palette[i * 3 + c]) * 255 / 63;
    busy_.assign(static_cast<std::size_t>(screen_width / Scenery::cell * (screen_height / Scenery::cell)), 0);

    // From the newest to the oldest, because newer ones hide the others.
    std::vector<const DrawnSprite*> all;
    const auto moved_pointer = drawn ? find_pointer(numbers, pointer, *drawn) : std::nullopt;
    if (moved_pointer) all.push_back(&*moved_pointer);
    if (drawn)
        for (auto it = drawn->rbegin(); it != drawn->rend(); ++it) all.push_back(&*it);
    for (const auto* next : all) {
        const auto& d = *next;
        const auto& s = *d.sprite;
        const int columns = std::min(s.width, screen_width - d.x), rows = std::min(s.height, screen_height - d.y);
        const auto wanted = [&](std::size_t at) { return d.colour < 0 ? s.pixels[at] : static_cast<std::uint8_t>(d.colour); };
        const auto counts = [&](std::size_t at) { return s.solid || s.pixels[at]; };
        auto* const start = &numbers[static_cast<std::size_t>(d.y * screen_width + d.x)];
        // Most are not there any more: look at a few pixels first.
        const auto size = s.pixels.size();
        int tried = 0, right = 0;
        for (std::size_t at = 0, step = size / 24 * 2 + 1, i = 0; i < 24 && i < size; ++i, at = (at + step) % size) {
            const int u = static_cast<int>(at) % s.width, v = static_cast<int>(at) / s.width;
            if (u >= columns || v >= rows || !counts(at)) continue;
            ++tried, right += start[v * screen_width + u] == wanted(at);
        }
        if (tried > 3 && right * 3 < tried) continue;
        std::vector<std::uint8_t> visible(size);
        std::size_t there = 0, all_of_it = 0;
        for (int v = 0; v < rows; ++v)
            for (int u = 0; u < columns; ++u) {
                const auto at = static_cast<std::size_t>(v * s.width + u);
                if (!counts(at)) continue;
                ++all_of_it;
                visible[at] = start[v * screen_width + u] == wanted(at);
                there += visible[at];
            }
        const bool small = all_of_it < 150;
        if (!there || there * 100 < all_of_it * (small ? 90 : 60)) continue;
        // In front of something with its own colour a letter would not be there.
        // Larger images can well go on in what is next to them.
        std::size_t edges = 0, outside = 0;
        for (std::size_t i = 0; i < s.borders.size(); i += 2) {
            const auto in = s.borders[i], out = s.borders[i + 1];
            const int u = static_cast<int>(out) % s.width, v = static_cast<int>(out) / s.width;
            if (u >= columns || v >= rows || !visible[in]) continue;
            ++edges, outside += start[v * screen_width + u] != wanted(in);
        }
        if (all_of_it < 600 && edges && outside * 5 < edges * 2) continue;

        // The colours tell whether the large image fits.
        const SpriteArt::Look* look = nullptr;
        float light = 1, least = 30;
        for (const auto& l : *s.looks) {
            float both = 0, own = 0, off = 0;
            for (std::size_t i = 0; i < l.samples; ++i)
                for (std::size_t c = 0; c < 3; ++c) both += palette_[l.numbers[i]][c] * l.colours[i][c], own += static_cast<float>(l.colours[i][c] * l.colours[i][c]);
            const float gain = own > 0 ? std::clamp(both / own, 0.0f, 1.0f) : 1;
            for (std::size_t i = 0; i < l.samples; ++i)
                for (std::size_t c = 0; c < 3; ++c) off = std::max(off, std::fabs(palette_[l.numbers[i]][c] - gain * l.colours[i][c]));
            if (l.flags & recomp::LargeImages::own) {
                look = &l, light = off < least && gain < 0.97f ? gain : 1;
                break;
            }
            if (off < least) least = off, look = &l, light = gain > 0.97f ? 1 : gain;
        }
        if (!look) continue;

        // During a race white is 255 and black is 192, and the game has another
        // set of pointers for that. The file has them in wrong colours, but they
        // are the same as those of the first set.
        int frame = look->frame;
        if (look->flags & recomp::LargeImages::pointer) {
            const auto shade = [&](std::size_t number) { return std::max({palette_[number][0], palette_[number][1], palette_[number][2]}); };
            if (shade(255) > shade(192)) {
                light = shade(255) / 255;
                const auto frames = art_->pixels(look->art).height / (s.height * scale);
                if (frame >= frames / 2) frame -= frames / 2;
            }
        }

        std::uint64_t signature = mix(mix(empty_hash, s.checksum), static_cast<std::uint64_t>(look - s.looks->data()));
        Shown item{&d, look, {}, d.x, d.y, frame, light, 0};
        if (look->flags & recomp::LargeImages::pointer) {
            item.x += pointer.right, item.y += pointer.down;
        } else {
            for (int v = d.y / Scenery::cell; v <= (d.y + rows - 1) / Scenery::cell; ++v)
                for (int u = d.x / Scenery::cell; u <= (d.x + columns - 1) / Scenery::cell; ++u) busy_[static_cast<std::size_t>(v * (screen_width / Scenery::cell) + u)] = 1;
        }
        signature = mix(mix(mix(signature, static_cast<std::uint64_t>(item.x + 1000)), static_cast<std::uint64_t>(item.y + 1000)), static_cast<std::uint64_t>(light * 1024));
        const auto add_colour = [&](std::size_t number) {
            for (const float c : palette_[number]) signature = mix(signature, static_cast<std::uint64_t>(c));
        };
        if (look->kind == recomp::LargeImages::mono) add_colour(d.colour < 0 ? look->colour : static_cast<std::size_t>(d.colour));
        if (look->kind == recomp::LargeImages::team)
            for (std::size_t i = first_team_colour; i <= last_team_colour; i += 19) add_colour(i);
        if (there < all_of_it)
            for (const auto v : visible) signature = mix(signature, v);
        item.signature = signature;

        for (int v = 0; v < rows; ++v)
            for (int u = 0; u < columns; ++u) {
                const auto at = static_cast<std::size_t>(v * s.width + u);
                if (visible[at]) start[v * screen_width + u] = (*d.behind)[at];
            }
        // Large letters reach a little into the empty pixels next to them.
        if (!s.solid) {
            const auto exact = visible;
            for (int v = 0; v < s.height; ++v)
                for (int u = 0; u < s.width; ++u) {
                    const auto at = static_cast<std::size_t>(v * s.width + u);
                    if (counts(at)) continue;
                    bool hidden = false, near = false;
                    for (int b = std::max(v - 1, 0); b <= std::min(v + 1, s.height - 1); ++b)
                        for (int a = std::max(u - 1, 0); a <= std::min(u + 1, s.width - 1); ++a) {
                            const auto other = static_cast<std::size_t>(b * s.width + a);
                            if (counts(other)) (exact[other] ? near : hidden) = true;
                        }
                    visible[at] = near || !hidden;
                }
        }
        item.visible = std::move(visible);
        shown.push_back(std::move(item));
    }
    std::reverse(shown.begin(), shown.end());

    constexpr auto tiles = static_cast<std::size_t>(tiles_across * tiles_down);
    std::vector<std::uint64_t> now(tiles, 0);
    used_.assign(tiles, 0);
    changed_.assign(tiles, 0);
    any_ = !shown.empty();
    if (signatures_.empty()) {
        if (!any_) return;
        signatures_.assign(tiles, 0);
        pixels_.assign(static_cast<std::size_t>(width) * height * 4, 0);
    }
    const auto each_tile = [](const Shown& s, const auto& work) {
        const int left = std::max((s.x + wing) / tile, 0), right = std::min((s.x + wing + s.drawn->sprite->width - 1) / tile, tiles_across - 1);
        const int top = std::max(s.y / tile, 0), bottom = std::min((s.y + s.drawn->sprite->height - 1) / tile, tiles_down - 1);
        for (int v = top; v <= bottom; ++v)
            for (int u = left; u <= right; ++u) work(static_cast<std::size_t>(v * tiles_across + u));
    };
    for (const auto& s : shown)
        each_tile(s, [&](std::size_t at) { now[at] = mix(now[at] ? now[at] : empty_hash, s.signature), used_[at] = 1; });
    for (std::size_t at = 0; at < tiles; ++at) {
        if (now[at] == signatures_[at]) continue;
        changed_[at] = 1;
        const auto x = at % tiles_across, y = at / tiles_across;
        for (std::size_t row = 0; row < tile * scale; ++row)
            std::memset(&pixels_[((y * tile * scale + row) * width + x * tile * scale) * 4], 0, tile * scale * 4);
    }
    signatures_ = std::move(now);
    for (const auto& s : shown) {
        bool needed = false;
        each_tile(s, [&](std::size_t at) { needed |= changed_[at] != 0; });
        if (needed) draw(s, changed_);
    }
}

void SpriteLayer::draw(const Shown& shown, const std::vector<std::uint8_t>& tiles) {
    const auto& sprite = *shown.drawn->sprite;
    const auto& look = *shown.look;
    const auto& art = art_->pixels(look.art);
    const int large_width = sprite.width * scale, large_height = sprite.height * scale;
    if (art.width != large_width || art.height < (shown.frame + 1) * large_height) return;
    const auto first = static_cast<std::size_t>(shown.frame) * static_cast<std::size_t>(large_height) * static_cast<std::size_t>(large_width);
    std::array<std::array<float, 3>, 256> ramp;
    const bool has_team = look.kind == recomp::LargeImages::team && !art.team.empty();
    if (has_team)
        for (int i = 0; i < 256; ++i) { // as in Scenery::light
            const float at = static_cast<float>(i * (last_team_colour - first_team_colour)) / 255;
            const int whole = std::min(static_cast<int>(at), last_team_colour - first_team_colour - 1);
            const float part = at - static_cast<float>(whole);
            const auto number = static_cast<std::size_t>(first_team_colour + whole);
            for (std::size_t c = 0; c < 3; ++c) ramp[static_cast<std::size_t>(i)][c] = palette_[number][c] * (1 - part) + palette_[number + 1][c] * part;
        }
    const auto& one = palette_[shown.drawn->colour < 0 ? look.colour : static_cast<std::size_t>(shown.drawn->colour)];
    for (int y = 0; y < large_height; ++y) {
        const int to_y = shown.y * scale + y;
        if (to_y < 0 || to_y >= height) continue;
        for (int x = 0; x < large_width; ++x) {
            const int to_x = (shown.x + wing) * scale + x;
            if (to_x < 0 || to_x >= width || !tiles[static_cast<std::size_t>(to_y / (tile * scale) * tiles_across + to_x / (tile * scale))]) continue;
            if (!shown.visible[static_cast<std::size_t>(y / scale * sprite.width + x / scale)]) continue;
            const auto at = first + static_cast<std::size_t>(y) * static_cast<std::size_t>(large_width) + static_cast<std::size_t>(x);
            const auto* from = &art.colours[at * 4];
            if (!from[3]) continue;
            float colour[3];
            for (std::size_t c = 0; c < 3; ++c) colour[c] = look.kind == recomp::LargeImages::mono ? one[c] : static_cast<float>(from[c]) * shown.light;
            if (has_team) {
                const float much = static_cast<float>(art.team[at * 2 + 1]) / 255;
                for (std::size_t c = 0; c < 3; ++c) colour[c] += (ramp[art.team[at * 2]][c] - colour[c]) * much;
            }
            const float cover = static_cast<float>(from[3]) / 255;
            auto* to = &pixels_[(static_cast<std::size_t>(to_y) * width + static_cast<std::size_t>(to_x)) * 4];
            for (std::size_t c = 0; c < 3; ++c) to[c] = static_cast<std::uint8_t>(colour[c] * cover + static_cast<float>(to[c]) * (1 - cover) + 0.5f);
            to[3] = static_cast<std::uint8_t>(255 * cover + static_cast<float>(to[3]) * (1 - cover) + 0.5f);
        }
    }
}

// With the same weights as "scaled" in finish.frag.
void SpriteLayer::blend(std::uint32_t* row, int y, const Scenery::Place& place) const {
    if (!any_ || !place.width || !place.height) return;
    const float size_x = static_cast<float>(screen_width * scale) / static_cast<float>(place.width), size_y = static_cast<float>(screen_height * scale) / static_cast<float>(place.height);
    const float at_y = (static_cast<float>(y) + 0.5f) * size_y - 0.5f, reach_y = std::clamp(size_y, 1.0f, 4.0f), reach_x = std::clamp(size_x, 1.0f, 4.0f);
    const int first_y = static_cast<int>(std::ceil(at_y - reach_y)), last_y = static_cast<int>(std::floor(at_y + reach_y));
    const auto tile_row = [](int v) { return std::clamp(v, 0, height - 1) / (tile * scale) * tiles_across; };
    const int rows[] = {tile_row(first_y), tile_row(last_y)};
    const int whole = place.width + 2 * place.wing;
    for (int x = 0; x < whole; ++x) {
        const float at_x = (static_cast<float>(x - place.wing) + 0.5f) * size_x + wing * scale - 0.5f;
        const int first_x = static_cast<int>(std::ceil(at_x - reach_x)), last_x = static_cast<int>(std::floor(at_x + reach_x));
        const int from = std::clamp(first_x, 0, width - 1) / (tile * scale), to = std::clamp(last_x, 0, width - 1) / (tile * scale);
        if (!used_[static_cast<std::size_t>(rows[0] + from)] && !used_[static_cast<std::size_t>(rows[1] + from)] &&
            !used_[static_cast<std::size_t>(rows[0] + to)] && !used_[static_cast<std::size_t>(rows[1] + to)])
            continue;
        float sum[4] = {}, weights = 0;
        for (int v = first_y; v <= last_y; ++v) {
            const float down = 1 - std::fabs(static_cast<float>(v) - at_y) / reach_y;
            const auto* line = &pixels_[static_cast<std::size_t>(std::clamp(v, 0, height - 1)) * width * 4];
            for (int u = first_x; u <= last_x; ++u) {
                const float weight = down * (1 - std::fabs(static_cast<float>(u) - at_x) / reach_x);
                const auto* pixel = line + std::clamp(u, 0, width - 1) * 4;
                for (int c = 0; c < 4; ++c) sum[c] += weight * pixel[c];
                weights += weight;
            }
        }
        if (sum[3] <= 0 || weights <= 0) continue;
        const float rest = 1 - sum[3] / weights / 255;
        const auto put = [&](int c, int shift) {
            const float colour = sum[c] / weights + static_cast<float>(row[x] >> shift & 255) * rest;
            return static_cast<std::uint32_t>(std::clamp(colour + 0.5f, 0.0f, 255.0f)) << shift;
        };
        row[x] = put(0, 16) | put(1, 8) | put(2, 0);
    }
}
