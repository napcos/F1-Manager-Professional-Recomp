#include "scenery.hpp"

#include "recomp/backgrounds.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <future>
#include <iterator>
#include <numeric>
#include <stdexcept>

#ifdef __GNUC__
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#ifdef __GNUC__
#pragma GCC diagnostic pop
#endif

namespace {
constexpr char magic[8] = {'F', '1', 'M', 'H', 'D', '0', '0', '2'};
constexpr int step = 4, samples = (Scenery::game_width / step) * (Scenery::game_height / step);
constexpr std::size_t columns_sampled = Scenery::game_width / step, rows_sampled = Scenery::game_height / step;
static_assert(rows_sampled < 256, "Scenery::find counts them in bytes");
constexpr int first_team_colour = 193, last_team_colour = 250;
constexpr std::size_t remembered = 6, remembered_unscaled = 12; // pictures
enum Kind : std::uint8_t { ignored, plain, team, painted }; // of a colour of a picture
// Where the game paints over "painted" colours with others of the team's, the
// large picture shows with that much more or less light, up to this difference.
constexpr int most_painted = 16;

using Box = Scenery::Box;
// The icons at the top right, and the two boxes that hold all of them.
constexpr Box icon_boxes[] = {{474, 0, 503, 37},  {503, 0, 543, 37},   {543, 0, 583, 37},   {583, 0, 602, 37},
                              {602, 0, 640, 36},  {602, 36, 640, 62},  {602, 62, 640, 93},  {602, 93, 640, 125}};
constexpr Box icon_row{474, 0, 640, 37}, icon_column{602, 0, 640, 125};
bool on_icons(int x, int y) { return icon_row.has(x, y) || icon_column.has(x, y); }
constexpr int icon_left = Scenery::icon_left, icon_height = Scenery::icon_height, icon_scale = Scenery::icon_scale;

// What the game's mouse pointer covers, with the question mark it sometimes has.
Box pointer_box(int x, int y) { return {x - 3, y - 3, x + 24, y + 36}; }

using Image = std::unique_ptr<stbi_uc, void (*)(void*)>;

// The weights with which pixels "first" and on make up one pixel of the result.
struct Taps {
    int first;
    std::vector<float> weights;
};
std::vector<Taps> taps(int count, double start, double size, int limit) {
    std::vector<Taps> all(static_cast<std::size_t>(count));
    const double reach = std::max(size, 1.0);
    for (int i = 0; i < count; ++i) {
        const double centre = start + (i + 0.5) * size - 0.5;
        const int first = static_cast<int>(std::ceil(centre - reach)), last = static_cast<int>(std::floor(centre + reach));
        auto& t = all[static_cast<std::size_t>(i)];
        t.first = std::clamp(first, 0, limit - 1);
        t.weights.assign(static_cast<std::size_t>(std::clamp(last, 0, limit - 1) - t.first + 1), 0.0f);
        double total = 0;
        for (int at = first; at <= last; ++at) total += std::max(0.0, 1 - std::fabs(at - centre) / reach);
        for (int at = first; at <= last; ++at) {
            const double weight = std::max(0.0, 1 - std::fabs(at - centre) / reach) / total;
            t.weights[static_cast<std::size_t>(std::clamp(at, 0, limit - 1) - t.first)] += static_cast<float>(weight);
        }
    }
    return all;
}
}

struct Scenery::Picture {
    Source source; // JPEG files; team is optional
    std::array<std::uint8_t, 256> kinds;
    std::array<std::uint8_t, 768> palette;
    std::uint32_t icons;          // whether it has them; in the file, the bits above are "patches"
    std::uint32_t rest_x, rest_y; // where the game's pointer is over nothing, or 0
    std::uint32_t still[4]; // left, top, right, bottom: what the game moves here is not shown
    bool borrows;           // whether it has the team's colour although the game does not give it that
    bool painted;           // whether it has such colours
    int patches;            // how much the background that the game draws around people and things may differ, or 0
    std::vector<std::uint8_t> pixels, sampled;
    std::vector<std::uint8_t> counts; // for each of the sampled ones: 1, or 0 when it is ignored
};

struct Scenery::Film {
    struct {
        std::uint32_t picture, left, top, width, height, frames;
        Part numbers; // PNG file: the game's frames below each other
    } head;
    std::vector<std::array<Part, 2>> parts; // of each frame, like art and team of a picture
    std::vector<std::uint8_t> pixels;                // the numbers, read when needed
    const std::uint8_t* frame(int number) const { return pixels.data() + static_cast<std::size_t>(number) * head.width * head.height; }
};

struct Scenery::Scaled {
    int number;
    Place place;
    Box box; // the part of the finished picture that it covers; unscaled, in pixels of the game
    std::vector<std::uint32_t> art;       // 0x00RRGGBB
    std::vector<std::uint8_t> mask, shade; // of the team's colour, or empty
    std::shared_ptr<Art> unscaled;         // instead of these three
};

Scenery::Scenery(const std::filesystem::path& file, const std::filesystem::path& own) : file_(file) {
    std::ifstream in(file, std::ios::binary);
    char name[8];
    std::uint32_t count = 0;
    if (!in.read(name, sizeof name) || std::memcmp(name, magic, sizeof magic) != 0 || !in.read(reinterpret_cast<char*>(&count), sizeof count) || count > 1000)
        throw std::runtime_error("not a file with pictures for this program");
    Part icons{};
    in.read(reinterpret_cast<char*>(&icons), sizeof icons);
    pictures_.resize(count);
    for (auto& p : pictures_) {
        p.pixels.resize(game_width * game_height);
        in.read(reinterpret_cast<char*>(&p.source.art), sizeof p.source.art);
        in.read(reinterpret_cast<char*>(&p.source.team), sizeof p.source.team);
        in.read(reinterpret_cast<char*>(&p.icons), sizeof p.icons);
        in.read(reinterpret_cast<char*>(&p.rest_x), sizeof p.rest_x);
        in.read(reinterpret_cast<char*>(&p.rest_y), sizeof p.rest_y);
        in.read(reinterpret_cast<char*>(p.still), sizeof p.still);
        in.read(reinterpret_cast<char*>(p.kinds.data()), static_cast<std::streamsize>(p.kinds.size()));
        in.read(reinterpret_cast<char*>(p.palette.data()), static_cast<std::streamsize>(p.palette.size()));
        in.read(reinterpret_cast<char*>(p.pixels.data()), static_cast<std::streamsize>(p.pixels.size()));
        if (!in) throw std::runtime_error("the file is cut short");
        if (!own.empty()) {
            const auto mine = recomp::OwnBackground::find(own, recomp::OwnBackground::checksum(p.pixels.data(), p.pixels.size()));
            p.source.own = mine.file;
            if (!mine.file.empty() && !mine.team) p.source.team = {};
        }
        p.patches = static_cast<int>(p.icons >> 1 & 255);
        p.icons &= 1;
        const auto has = [&](Kind kind) { return std::find(p.kinds.begin(), p.kinds.end(), kind) != p.kinds.end(); };
        p.painted = has(painted);
        p.borrows = p.source.team.size && !has(team) && !p.painted;
        for (int y = step / 2; y < game_height; y += step)
            for (int x = step / 2; x < game_width; x += step) p.sampled.push_back(p.pixels[static_cast<std::size_t>(y * game_width + x)]);
        for (const auto number : p.sampled) p.counts.push_back(p.kinds[number] != ignored);
    }
    if (!in.read(reinterpret_cast<char*>(&count), sizeof count) || count > 1000) throw std::runtime_error("the file is cut short");
    films_.resize(count);
    for (auto& f : films_) {
        in.read(reinterpret_cast<char*>(&f.head), sizeof f.head);
        const auto& h = f.head;
        if (!in || h.picture >= pictures_.size() || h.width == 0 || h.height == 0 || h.left > game_width || h.width > game_width - h.left ||
            h.top > game_height || h.height > game_height - h.top || h.frames == 0 || h.frames > 1000)
            throw std::runtime_error("the file has a film that does not fit");
        f.parts.resize(h.frames);
        in.read(reinterpret_cast<char*>(f.parts.data()), static_cast<std::streamsize>(h.frames * sizeof f.parts[0]));
        if (!in) throw std::runtime_error("the file is cut short");
    }
    // Until the game has shown the team's colour: yellow, as the car is in the pits.
    for (int i = 0; i < 256; ++i) {
        constexpr int yellow[] = {220, 205, 20};
        for (std::size_t c = 0; c < 3; ++c) last_team_[static_cast<std::size_t>(i)][c] = i < 64 ? 255 - (255 - yellow[c]) * i / 64 : yellow[c] * (255 - i) / 191;
    }
    drawn_.resize(game_width * game_height);
    constexpr int width = (game_width - icon_left) * icon_scale, height = icon_height * icon_scale;
    icons_.resize(static_cast<std::size_t>(width * height * 3));
    if (icons.size != icons_.size()) throw std::runtime_error("the icons are missing");
    in.seekg(icons.offset);
    if (!in.read(reinterpret_cast<char*>(icons_.data()), static_cast<std::streamsize>(icons_.size()))) throw std::runtime_error("the file is cut short");
}
Scenery::~Scenery() = default;

// The picture that fills the sides of the screen, and one in front of it that
// has none of its own there, such as a small panel. -1 for none.
std::array<int, 2> Scenery::find(const std::uint8_t* pixels) const {
    std::uint8_t now[samples];
    auto* to = now;
    for (int y = step / 2; y < game_height; y += step)
        for (int x = step / 2; x < game_width; x += step) *to++ = pixels[y * game_width + x];
    // An empty screen has the same pixels as the dark or bright parts of some
    // pictures. No picture is that much of one colour.
    std::array<int, 256> uses{};
    for (const auto pixel : now) ++uses[pixel];
    if (*std::max_element(uses.begin(), uses.end()) > samples * 95 / 100) return {-1, -1};
    // "where" has 1 for the samples that count. Adding up each column in bytes
    // lets the compiler compare many samples at once.
    const auto best = [&](int most, int skip, const std::uint8_t* where) {
        int found = -1;
        for (int i = 0; i < static_cast<int>(pictures_.size()); ++i) {
            if (i == skip) continue;
            const auto& p = pictures_[static_cast<std::size_t>(i)];
            std::uint8_t sums[columns_sampled] = {};
            for (std::size_t y = 0; y < rows_sampled; ++y) {
                const auto *mine = now + y * columns_sampled, *its = &p.sampled[y * columns_sampled], *counts = &p.counts[y * columns_sampled],
                           *here = where + y * columns_sampled;
                for (std::size_t x = 0; x < columns_sampled; ++x) sums[x] = static_cast<std::uint8_t>(sums[x] + ((mine[x] == its[x]) & counts[x] & here[x]));
            }
            int same = std::accumulate(std::begin(sums), std::end(sums), 0);
            // Some backgrounds share most of their pixels: do not go back and forth.
            if (i == current_ || i == over_) same += samples / 100;
            if (same > most) most = same, found = i;
        }
        return found;
    };
    std::uint8_t where[samples];
    std::fill(std::begin(where), std::end(where), std::uint8_t{1});
    const int first = best(samples / 8, -1, where);
    if (first < 0) return {-1, -1};
    const auto& p = pictures_[static_cast<std::size_t>(first)];
    for (std::size_t k = 0; k < samples; ++k) where[k] = now[k] != p.sampled[k] || !p.counts[k];
    int second = best(samples / 20, first, where);
    // The bar with buttons at the bottom is the same in many pictures and says nothing.
    constexpr int columns[] = {2, 6, 633, 637}, rows = 430;
    const auto sides = [&](int number) {
        if (number < 0) return -1;
        const auto& q = pictures_[static_cast<std::size_t>(number)];
        int same = 0;
        for (int y = 0; y < rows; ++y)
            for (const int x : columns) {
                const auto at = static_cast<std::size_t>(y * game_width + x);
                same += pixels[at] == q.pixels[at] && q.kinds[pixels[at]] != ignored;
            }
        return same;
    };
    int behind = first;
    if (sides(second) > sides(first)) std::swap(behind, second);
    // Without its sides it is another picture, one that the file does not have.
    if (sides(behind) < rows * static_cast<int>(std::size(columns)) / 5) return {-1, -1};
    return {behind, second};
}

// The game fades by darkening its palette. Any other change means that the
// palette is not that of the picture.
bool Scenery::light(const Picture& picture, const std::uint8_t* pixels, const std::uint8_t* palette, bool behind) {
    std::array<int, 256> uses{};
    for (std::size_t i = 0; i < picture.pixels.size(); i += 7)
        if (pixels[i] == picture.pixels[i] && picture.kinds[pixels[i]] == plain) ++uses[pixels[i]];
    uses[255] = 0; // the game makes this one black, whatever the picture says
    double both = 0, own = 0, count = 0;
    for (std::size_t i = 0; i < 256; ++i) {
        for (std::size_t c = 0; c < 3; ++c) {
            const double now = palette[i * 3 + c] * 255 / 63.0, then = picture.palette[i * 3 + c];
            both += uses[i] * now * then;
            own += uses[i] * then * then;
        }
        count += uses[i];
    }
    const double gain = !behind ? brightness_ / 256.0 : own > 0 ? both / own : 1;
    double off = 0;
    for (std::size_t i = 0; i < 256; ++i)
        for (std::size_t c = 0; c < 3; ++c) off += uses[i] * std::fabs(palette[i * 3 + c] * 255 / 63.0 - picture.palette[i * 3 + c] * gain);
    const bool right = count > 0 && off / (count * 3) < 14;
    if (!behind) return right;
    brightness_ = static_cast<int>(std::lround(std::clamp(gain, 0.0, 1.0) * 256));
    if (std::abs(brightness_ - 256) < 8) brightness_ = 256; // the palette is not precise
    if (picture.borrows) {
        for (std::size_t i = 0; i < team_.size(); ++i)
            for (std::size_t c = 0; c < 3; ++c) team_[i][c] = last_team_[i][c] * brightness_ >> 8;
        return right;
    }
    bool given = false; // or are these still the colours of the file, which stand in for those of the team?
    for (std::size_t i = first_team_colour * 3; i < (last_team_colour + 1) * 3; ++i) given |= std::abs(palette[i] * 255 / 63 - picture.palette[i]) > 8;
    for (int i = 0; i < 256; ++i) {
        const float at = static_cast<float>(i * (last_team_colour - first_team_colour)) / 255;
        const int whole = std::min(static_cast<int>(at), last_team_colour - first_team_colour - 1);
        const float part = at - static_cast<float>(whole);
        const auto* colour = palette + (first_team_colour + whole) * 3;
        for (std::size_t c = 0; c < 3; ++c)
            team_[static_cast<std::size_t>(i)][c] =
                static_cast<int>(std::lround((static_cast<float>(colour[c]) * (1 - part) + static_cast<float>(colour[c + 3]) * part) * 255 / 63));
    }
    if (right && given && brightness_ == 256) last_team_ = team_;
    return right;
}

namespace {
// The loops below run for every pixel of every frame. They are plain enough for
// the compiler to work on many pixels at once.
void equal_row(const std::uint8_t* pixels, const std::uint8_t* picture, const std::uint8_t* counted, std::uint8_t* same) {
    for (int x = 0; x < Scenery::game_width; ++x) same[x] = (pixels[x] == picture[x]) & counted[x];
}

// 1 where the map has 1, and so have at least 60% of the 5x5 pixels around.
void mostly_row(const std::vector<std::uint8_t>& map, int y, std::uint8_t* shows) {
    constexpr int w = Scenery::game_width, h = Scenery::game_height;
    const int top = std::max(y - 2, 0), bottom = std::min(y + 2, h - 1);
    std::uint8_t columns[w + 4] = {}; // with two empty ones on each side
    for (int v = top; v <= bottom; ++v) {
        const auto* line = &map[static_cast<std::size_t>(v * w)];
        for (int x = 0; x < w; ++x) columns[x + 2] = static_cast<std::uint8_t>(columns[x + 2] + line[x]);
    }
    const auto* here = &map[static_cast<std::size_t>(y * w)];
    const auto enough = [&](int across) { return (across * (bottom - top + 1) * 3 + 4) / 5; };
    const auto row = [&](int from, int to, int needed) {
        for (int x = from; x < to; ++x) {
            const auto sum = static_cast<std::uint8_t>(columns[x] + columns[x + 1] + columns[x + 2] + columns[x + 3] + columns[x + 4]);
            shows[x] = here[x] & (sum >= static_cast<std::uint8_t>(needed));
        }
    };
    row(0, 1, enough(3));
    row(1, 2, enough(4));
    row(2, w - 2, enough(5));
    row(w - 2, w - 1, enough(4));
    row(w - 1, w, enough(3));
}
}

namespace {
// Adds to "same" what looks much like the picture and hangs together with its
// edges, so that no holes appear in what is drawn in front.
void find_patches(const std::vector<std::uint8_t>& picture, const std::array<std::uint8_t, 768>& palette, const std::uint8_t* pixels,
                  int most, std::vector<std::uint8_t>& same) {
    constexpr int w = Scenery::game_width, h = Scenery::game_height;
    constexpr int bottom = 440;            // the bar below has only writing on it
    constexpr int most_lighter = 15;       // mostly these pieces are darker, from shadows
    constexpr int most_other = 12;         // how much of the difference is not from being darker or lighter
    // Of the pixels around, because both are mixed from dots, but not the same ones.
    const auto alike = [&](int x, int y) {
        int now[3] = {}, usual[3] = {}, count = 0;
        for (int v = std::max(y - 1, 0); v <= std::min(y + 1, h - 1); ++v)
            for (int u = std::max(x - 1, 0); u <= std::min(x + 1, w - 1); ++u, ++count) {
                const auto at = static_cast<std::size_t>(v * w + u);
                for (std::size_t c = 0; c < 3; ++c) now[c] += palette[pixels[at] * std::size_t{3} + c], usual[c] += palette[picture[at] * std::size_t{3} + c];
            }
        const int light = now[0] + now[1] + now[2], usual_light = std::max(usual[0] + usual[1] + usual[2], 1);
        for (int c = 0; c < 3; ++c) {
            const int more = now[c] - usual[c];
            if (more > std::min(most, most_lighter) * count || more < -most * count) return false;
            if (std::abs(now[c] - static_cast<int>(std::int64_t{usual[c]} * light / usual_light)) > most_other * count) return false;
        }
        return true;
    };
    std::vector<std::uint8_t> seen(same.size());
    std::vector<int> next;
    const auto visit = [&](int x, int y) {
        if (x < 0 || x >= w || y < 0 || y >= h) return;
        const auto at = static_cast<std::size_t>(y * w + x);
        if (seen[at]) return;
        seen[at] = 1;
        if (same[at] || (y < bottom && alike(x, y))) next.push_back(y * w + x);
    };
    for (int x = 0; x < w; ++x) visit(x, 0), visit(x, h - 1);
    for (int y = 0; y < h; ++y) visit(0, y), visit(w - 1, y);
    while (!next.empty()) {
        const int at = next.back(), x = at % w, y = at / w;
        next.pop_back();
        same[static_cast<std::size_t>(at)] = 1;
        visit(x - 1, y), visit(x + 1, y), visit(x, y - 1), visit(x, y + 1);
    }
}
}

// Notes which pixels of a picture count.
void Scenery::remember(Counted& counted, int number) const {
    if (number < 0 || counted.number == number) return;
    const auto& picture = pictures_[static_cast<std::size_t>(number)];
    counted.number = number;
    counted.pixels.resize(picture.pixels.size());
    std::transform(picture.pixels.begin(), picture.pixels.end(), counted.pixels.begin(),
                   [&](std::uint8_t pixel) { return static_cast<std::uint8_t>(picture.kinds[pixel] != ignored); });
}

void Scenery::compare(const Picture& picture, const std::uint8_t* pixels, const Pointer& pointer, const Share& share) {
    constexpr int w = game_width, h = game_height;
    std::vector<std::uint8_t> same(drawn_.size());
    const Box at_pointer = pointer_box(pointer.x, pointer.y);
    const Box still{static_cast<int>(picture.still[0]), static_cast<int>(picture.still[1]), static_cast<int>(std::min<std::uint32_t>(picture.still[2], w)),
                    static_cast<int>(std::min<std::uint32_t>(picture.still[3], h))};
    const Film* film = film_ >= 0 ? &films_[static_cast<std::size_t>(film_)] : nullptr;
    shift_.assign(picture.painted ? same.size() : 0, no_shift);
    std::vector<std::int8_t> steps(shift_.size());
    std::vector<std::uint8_t> repainted(shift_.size());
    remember(counted_, current_);
    remember(over_counted_, over_);
    share(h / 16, [&](int part) {
        for (int y = part * 16; y < (part + 1) * 16; ++y) {
            const auto row = static_cast<std::size_t>(y * w);
            equal_row(&pixels[row], &picture.pixels[row], &counted_.pixels[row], &same[row]);
            if (picture.painted) {
                for (std::size_t at = row; at < row + w; ++at) {
                    const int by = pixels[at] - picture.pixels[at];
                    if (picture.kinds[pixels[at]] != painted || picture.kinds[picture.pixels[at]] != painted || std::abs(by) > most_painted) continue;
                    same[at] = repainted[at] = true;
                    steps[at] = static_cast<std::int8_t>(by);
                }
            }
            if (film && y >= static_cast<int>(film->head.top) && y < static_cast<int>(film->head.top + film->head.height)) {
                const auto* line = film->frame(frame_) + (static_cast<std::size_t>(y) - film->head.top) * film->head.width;
                for (std::size_t x = 0; x < film->head.width; ++x) same[row + film->head.left + x] = pixels[row + film->head.left + x] == line[x];
            }
            // Small movements of people that the large picture shows in one place.
            if (y >= still.top && y < still.bottom)
                for (int x = still.left; x < still.right; ++x)
                    if (!at_pointer.has(x, y)) same[row + static_cast<std::size_t>(x)] = true;
            // The game leaves a few wrong pixels in the first column of some screens.
            same[row] = same[row + 1];
            same[row + w - 1] = same[row + w - 2];
        }
    });
    if (picture.patches) find_patches(picture.pixels, picture.palette, pixels, picture.patches, same);
    if (picture.painted) {
        // The mean of the pixels around, because the game mixes shades by dots.
        share(h / 16, [&](int part) {
            for (int y = part * 16; y < (part + 1) * 16; ++y) {
                for (int x = 0; x < w; ++x) {
                    if (!repainted[static_cast<std::size_t>(y * w + x)]) continue;
                    int sum = 0, count = 0;
                    for (int v = std::max(y - 1, 0); v <= std::min(y + 1, h - 1); ++v)
                        for (int u = std::max(x - 1, 0); u <= std::min(x + 1, w - 1); ++u)
                            sum += steps[static_cast<std::size_t>(v * w + u)], count += repainted[static_cast<std::size_t>(v * w + u)];
                    shift_[static_cast<std::size_t>(y * w + x)] = static_cast<std::uint8_t>(no_shift + sum * 255 / (count * (last_team_colour - first_team_colour)));
                }
            }
        });
    }
    const auto* over = over_ >= 0 ? &pictures_[static_cast<std::size_t>(over_)] : nullptr;
    std::vector<std::uint8_t> same_over(over ? same.size() : 0);
    if (over)
        for (std::size_t row = 0; row < same.size(); row += w) equal_row(&pixels[row], &over->pixels[row], &over_counted_.pixels[row], &same_over[row]);
    // Single pixels that happen to be the same inside something else do not
    // count: three of five around must be the same too.
    in_front_.assign(same.size(), 0);
    share(h / 16, [&](int part) {
        for (int y = part * 16; y < (part + 1) * 16; ++y) {
            const auto row = static_cast<std::size_t>(y * w);
            std::uint8_t shows[game_width];
            mostly_row(same, y, shows);
            auto *drawn = &drawn_[row], *front = &in_front_[row];
            for (int x = 0; x < w; ++x) drawn[x] = !shows[x];
            if (!over) continue;
            mostly_row(same_over, y, shows);
            for (int x = 0; x < w; ++x) {
                const auto in_front = static_cast<std::uint8_t>(shows[x] & drawn[x]);
                drawn[x] ^= in_front;
                front[x] = static_cast<std::uint8_t>(-in_front);
            }
        }
    });
}

// Puts what the game drew in the wide layer: the icons in its corner and the
// pointer where the mouse is.
void Scenery::arrange(const std::uint8_t* pixels, const std::uint8_t* palette, const Pointer& pointer, bool icons, std::vector<std::uint8_t>& layer) {
    const int more = place_.wing_units(), width = game_width + 2 * more, move = icons ? more : 0;
    const auto stride = (static_cast<std::size_t>(width) * 3 + 3) & ~std::size_t{3};
    layer.assign(stride * game_height, 0);
    visible_.assign(static_cast<std::size_t>(width * game_height), 0);
    std::array<std::array<std::uint8_t, 3>, 256> colours;
    for (std::size_t i = 0; i < 256; ++i)
        for (std::size_t c = 0; c < 3; ++c) colours[i][c] = static_cast<std::uint8_t>(palette[i * 3 + 2 - c] * 255 / 63);
    const auto put = [&](int from_x, int from_y, int x, int y, bool visible) {
        x += more;
        if (x < 0 || x >= width || y < 0 || y >= game_height) return;
        const auto& colour = colours[pixels[from_y * game_width + from_x]];
        std::copy(colour.begin(), colour.end(), &layer[static_cast<std::size_t>(game_height - 1 - y) * stride + static_cast<std::size_t>(x) * 3]);
        visible_[static_cast<std::size_t>(y * width + x)] = visible ? 255 : 0;
    };
    const Box box = pointer_box(pointer.x, pointer.y);
    const bool shifted = pointer.right || pointer.down;
    for (int y = 0; y < game_height; ++y) {
        const auto* from = pixels + y * game_width;
        const auto* drawn = &drawn_[static_cast<std::size_t>(y * game_width)];
        auto* to = &layer[static_cast<std::size_t>(game_height - 1 - y) * stride + static_cast<std::size_t>(more) * 3];
        auto* visible = &visible_[static_cast<std::size_t>(y * width + more)];
        for (int x = 0; x < game_width; ++x, to += 3) {
            const auto& colour = colours[from[x]];
            to[0] = colour[0], to[1] = colour[1], to[2] = colour[2];
        }
        for (int x = 0; x < game_width; ++x) visible[x] = static_cast<std::uint8_t>(-drawn[x]);
        if (shifted && y >= box.top && y < box.bottom)
            for (int x = std::max(box.left, 0); x < std::min(box.right, game_width); ++x) visible[x] = 0;
        if (!move) continue;
        for (int x = icon_row.left; x < game_width; ++x) {
            if (!on_icons(x, y) || (!shifted && box.has(x, y))) continue;
            to = &layer[static_cast<std::size_t>(game_height - 1 - y) * stride + static_cast<std::size_t>(more + x) * 3];
            to[0] = to[1] = to[2] = visible[x] = 0;
        }
    }
    if (icons) {
        for (int i = 0; i < icon_count; ++i) {
            const auto& b = icon_boxes[i];
            int lit = 0, seen = 0;
            for (int y = b.top; y < b.bottom; ++y) {
                for (int x = b.left; x < b.right; ++x) {
                    if (move) put(x, y, x + move, y, false);
                    if (box.has(x, y)) continue;
                    ++seen;
                    lit += drawn_[static_cast<std::size_t>(y * game_width + x)];
                }
            }
            // Behind the pointer an icon stays as it was.
            if (seen * 2 > (b.right - b.left) * (b.bottom - b.top)) on_[static_cast<std::size_t>(i)] = lit * 12 > seen;
        }
    }
    if (shifted) {
        for (int y = std::max(box.top, 0); y < std::min(box.bottom, game_height); ++y)
            for (int x = std::max(box.left, 0); x < std::min(box.right, game_width); ++x)
                if (drawn_[static_cast<std::size_t>(y * game_width + x)]) put(x, y, x + pointer.right, y + pointer.down, true);
    }
    // Around what is visible the layer repeats its colours, so that enlarging
    // does not mix in the background of the game.
    auto known = visible_;
    for (int round = 0; round < 2; ++round) {
        const auto before = known;
        std::vector<std::uint8_t> columns(static_cast<std::size_t>(width + 2)), near(static_cast<std::size_t>(width));
        for (int y = 0; y < game_height; ++y) {
            // Only the pixels next to a known one need a closer look.
            const auto* here = &before[static_cast<std::size_t>(y * width)];
            const auto *above = y > 0 ? here - width : here, *under = y < game_height - 1 ? here + width : here;
            for (std::size_t x = 0; x < near.size(); ++x) columns[x + 1] = above[x] | here[x] | under[x];
            for (std::size_t x = 0; x < near.size(); ++x) near[x] = static_cast<std::uint8_t>((columns[x] | columns[x + 1] | columns[x + 2]) & ~here[x]);
            for (int x = 0; x < width; ++x) {
                const auto at = static_cast<std::size_t>(y * width + x);
                if (!near[static_cast<std::size_t>(x)]) continue;
                int sum[3] = {}, count = 0;
                for (int v = std::max(y - 1, 0); v <= std::min(y + 1, game_height - 1); ++v) {
                    for (int u = std::max(x - 1, 0); u <= std::min(x + 1, width - 1); ++u) {
                        if (!before[static_cast<std::size_t>(v * width + u)]) continue;
                        const auto* from = &layer[static_cast<std::size_t>(game_height - 1 - v) * stride + static_cast<std::size_t>(u) * 3];
                        for (int c = 0; c < 3; ++c) sum[c] += from[c];
                        ++count;
                    }
                }
                if (!count) continue;
                for (int c = 0; c < 3; ++c) layer[static_cast<std::size_t>(game_height - 1 - y) * stride + static_cast<std::size_t>(x) * 3 + static_cast<std::size_t>(c)] = static_cast<std::uint8_t>(sum[c] / count);
                known[at] = 255;
            }
        }
    }
}

// A picture and where the team's colour goes, the mask and the shade side by
// side. Either has no pixels when it could not be read.
struct Scenery::Files {
    Image art{nullptr, stbi_image_free}, team{nullptr, stbi_image_free};
    int width = 0, height = 0;
    // The part of the art to show. The player's pictures may have any shape.
    int left = 0, top = 0, stride = 0;
    bool usable = false;
};

namespace {
Image decode_bytes(const std::vector<std::uint8_t>& bytes, int channels, int& width, int& height) {
    int stored = 0;
    return Image(stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height, &stored, channels), stbi_image_free);
}
Image decode_part(std::ifstream& in, std::uint32_t offset, std::uint32_t size, int channels, int& width, int& height) {
    std::vector<std::uint8_t> bytes(std::min<std::uint32_t>(size, 64u << 20));
    in.seekg(offset);
    in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return in ? decode_bytes(bytes, channels, width, height) : Image(nullptr, stbi_image_free);
}
}

Scenery::Files Scenery::decode(const Source& source, int channels, const Share& share) const {
    Files files;
    int team_width = 0, team_height = 0;
    bool own = false;
    share(2, [&](int which) {
        std::ifstream in(file_, std::ios::binary);
        if (which) {
            if (source.team.size) files.team = decode_part(in, source.team.offset, source.team.size, 1, team_width, team_height);
            return;
        }
        if (!source.own.empty()) {
            std::ifstream mine(source.own, std::ios::binary);
            const std::vector<std::uint8_t> bytes{std::istreambuf_iterator<char>(mine), {}};
            if (!bytes.empty()) files.art = decode_bytes(bytes, channels, files.width, files.height);
            own = files.art != nullptr;
        }
        if (!own) files.art = decode_part(in, source.art.offset, source.art.size, channels, files.width, files.height);
    });
    if (!files.art) return files;
    files.stride = files.width;
    if (files.team && (team_width != 2 * files.width || team_height != files.height)) {
        files.team = nullptr;
        if (!own) return files;
    }
    if (source.team.size && !files.team && !own) return files;
    if (own) {
        using Shape = recomp::OwnBackground;
        const int width = std::min(files.width, std::max(1, static_cast<int>(std::int64_t{files.height} * Shape::width / Shape::height)));
        const int height = std::min(files.height, std::max(1, static_cast<int>((std::int64_t{files.width} * Shape::height + Shape::width / 2) / Shape::width)));
        // One of them is all there is, give or take the rounding.
        if (files.width - width > 1 || files.height - height > 1) {
            files.left = (files.width - width) / 2, files.top = (files.height - height) / 2;
            files.width = width, files.height = height;
            files.team = nullptr; // was not made for this
        }
    }
    files.usable = true;
    return files;
}

// Like scale, but leaves that to others.
std::shared_ptr<Scenery::Scaled> Scenery::read(const Source& source, int number, const Box& part) const {
    const auto files = decode(source, 4, [](int, const std::function<void(int)>& work) {
        auto team = std::async(std::launch::async, work, 1);
        work(0);
        team.get();
    });
    if (!files.usable) return nullptr;
    const auto w = static_cast<std::size_t>(files.width), h = static_cast<std::size_t>(files.height);
    auto art = std::make_shared<Art>();
    art->width = files.width, art->height = files.height;
    art->colours.resize(w * h * 4);
    for (std::size_t y = 0; y < h; ++y)
        std::copy_n(files.art.get() + ((static_cast<std::size_t>(files.top) + y) * static_cast<std::size_t>(files.stride) + static_cast<std::size_t>(files.left)) * 4, w * 4,
                    &art->colours[y * w * 4]);
    if (files.team) {
        art->team.resize(w * h * 2);
        for (std::size_t y = 0; y < h; ++y) {
            const auto* from = files.team.get() + y * w * 2;
            auto* to = &art->team[y * w * 2];
            for (std::size_t x = 0; x < w; ++x) to[x * 2] = from[x], to[x * 2 + 1] = from[x + w];
        }
    }
    auto result = std::make_shared<Scaled>();
    result->number = number;
    result->box = part;
    result->unscaled = std::move(art);
    return result;
}

std::shared_ptr<Scenery::Scaled> Scenery::scale(int number, const Place& place, const Share& share) const {
    const auto& p = pictures_[static_cast<std::size_t>(number)];
    return scale(p.source, number, {-wing, 0, game_width + wing, game_height}, place, share);
}

// "part" is what the files show, in pixels of the game.
std::shared_ptr<Scenery::Scaled> Scenery::scale(const Source& source, int number, const Box& part, const Place& place, const Share& share) const {
    if (unscaled_) return read(source, number, part);
    const auto files = decode(source, 3, share);
    if (!files.usable) return nullptr;
    const int width = files.width, height = files.height;
    const bool colours = files.team != nullptr;

    auto scaled = std::make_shared<Scaled>();
    scaled->number = number;
    scaled->place = place;
    // The pixels whose centre is on the part.
    const double unit = static_cast<double>(game_width) / place.width, unit_down = static_cast<double>(game_height) / place.height;
    auto& box = scaled->box;
    box.left = std::max(static_cast<int>(std::ceil(part.left / unit + place.wing - 0.5)), 0);
    box.right = std::min(static_cast<int>(std::ceil(part.right / unit + place.wing - 0.5)), place.width + 2 * place.wing);
    box.top = std::max(static_cast<int>(std::ceil(part.top / unit_down - 0.5)), 0);
    box.bottom = std::min(static_cast<int>(std::ceil(part.bottom / unit_down - 0.5)), place.height);
    const int full = box.right - box.left, lines = box.bottom - box.top;
    if (full <= 0 || lines <= 0) return nullptr;
    const auto size = static_cast<std::size_t>(full) * static_cast<std::size_t>(lines);
    scaled->art.resize(size);
    if (colours) scaled->mask.resize(size), scaled->shade.resize(size);
    // Pixels of the files for one of the game.
    const double ratio = static_cast<double>(width) / (part.right - part.left), ratio_down = static_cast<double>(height) / (part.bottom - part.top);
    const auto columns = taps(full, ((box.left - place.wing) * unit - part.left) * ratio, unit * ratio, width);
    const auto rows = taps(lines, (box.top * unit_down - part.top) * ratio_down, unit_down * ratio_down, height);
    constexpr int together = 8;
    share((lines + together - 1) / together, [&](int group) {
        std::vector<float> line(static_cast<std::size_t>(width) * 5);
        for (int y = group * together; y < std::min((group + 1) * together, lines); ++y) {
            std::fill(line.begin(), line.end(), 0.0f);
            const auto& down = rows[static_cast<std::size_t>(y)];
            const auto w = static_cast<std::size_t>(width);
            for (std::size_t k = 0; k < down.weights.size(); ++k) {
                const auto from_row = static_cast<std::size_t>(down.first) + k;
                const float weight = down.weights[k];
                const auto* from = files.art.get() + ((static_cast<std::size_t>(files.top) + from_row) * static_cast<std::size_t>(files.stride) + static_cast<std::size_t>(files.left)) * 3;
                for (std::size_t i = 0; i < w * 3; ++i) line[i] += weight * static_cast<float>(from[i]);
                if (!colours) continue;
                const auto* values = files.team.get() + from_row * w * 2;
                for (std::size_t i = 0; i < w * 2; ++i) line[w * 3 + i] += weight * static_cast<float>(values[i]);
            }
            const auto begin = static_cast<std::size_t>(y) * static_cast<std::size_t>(full);
            for (int x = 0; x < full; ++x) {
                const auto& t = columns[static_cast<std::size_t>(x)];
                float sum[5] = {0.5f, 0.5f, 0.5f, 0.5f, 0.5f};
                for (std::size_t k = 0; k < t.weights.size(); ++k) {
                    const auto at = static_cast<std::size_t>(t.first) + k;
                    for (std::size_t c = 0; c < 3; ++c) sum[c] += t.weights[k] * line[at * 3 + c];
                    if (colours) sum[3] += t.weights[k] * line[w * 3 + at], sum[4] += t.weights[k] * line[w * 4 + at];
                }
                const auto to = begin + static_cast<std::size_t>(x);
                scaled->art[to] = static_cast<std::uint32_t>(sum[0]) << 16 | static_cast<std::uint32_t>(sum[1]) << 8 | static_cast<std::uint32_t>(sum[2]);
                if (colours) scaled->mask[to] = static_cast<std::uint8_t>(sum[3]), scaled->shade[to] = static_cast<std::uint8_t>(sum[4]);
            }
        }
    });
    return scaled;
}

// Which frame the game shows, or -1.
int Scenery::find_frame(Film& film, const Picture& picture, const std::uint8_t* pixels) const {
    const auto& h = film.head;
    const auto size = static_cast<std::size_t>(h.width) * h.height;
    if (film.pixels.empty()) {
        std::ifstream in(file_, std::ios::binary);
        int width = 0, height = 0;
        const auto image = decode_part(in, h.numbers.offset, h.numbers.size, 1, width, height);
        film.pixels.assign(size * h.frames, 0);
        if (image && width == static_cast<int>(h.width) && height == static_cast<int>(h.height * h.frames))
            std::copy_n(image.get(), film.pixels.size(), film.pixels.begin());
        else film.parts.clear(); // unusable
    }
    if (film.parts.empty()) return -1;
    constexpr std::size_t every = 7; // not a divisor of the widths, so that all columns count
    const auto count = [&](const auto& expected) {
        int same = 0;
        for (std::size_t i = 0; i < size; i += every)
            same += pixels[(h.top + i / h.width) * game_width + h.left + i % h.width] == expected(i);
        return same;
    };
    // Without a film the background shows, or something else.
    int best = -1;
    int most = std::max(count([&](std::size_t i) { return picture.pixels[(h.top + i / h.width) * game_width + h.left + i % h.width]; }), static_cast<int>(size / every / 2));
    for (int k = 0; k < static_cast<int>(h.frames); ++k) {
        const auto* frame = film.frame(k);
        const int same = count([&](std::size_t i) { return frame[i]; });
        if (same > most) most = same, best = k;
    }
    return best;
}

void Scenery::show_film(const std::uint8_t* pixels, const Share& share) {
    const int film_before = film_, frame_before = frame_;
    film_ = -1;
    if (current_ < 0) {
        frame_art_ = nullptr;
        return;
    }
    for (std::size_t i = 0; i < films_.size() && film_ < 0; ++i) {
        auto& film = films_[i];
        if (static_cast<int>(film.head.picture) != current_) continue;
        const int frame = find_frame(film, pictures_[static_cast<std::size_t>(current_)], pixels);
        if (frame < 0) continue;
        film_ = static_cast<int>(i), frame_ = frame;
        if (film_ == film_before && frame_ == frame_before && frame_art_ && (unscaled_ || frame_art_->place == place_)) return;
        const auto& h = film.head;
        const Box box{static_cast<int>(h.left), static_cast<int>(h.top), static_cast<int>(h.left + h.width), static_cast<int>(h.top + h.height)};
        const auto& parts = film.parts[static_cast<std::size_t>(frame)];
        frame_art_ = scale({parts[0], parts[1], {}}, frame, box, place_, share);
        if (!frame_art_) film_ = -1;
    }
    if (film_ < 0) frame_art_ = nullptr;
}

// icons_ has for each pixel how light it is, how much it covers of what is
// behind it, and how much of the game's own icon shows when that is lit.
void Scenery::scale_icons() {
    constexpr int from_width = (game_width - icon_left) * icon_scale, from_height = icon_height * icon_scale;
    auto& to = icon_art_;
    const double size = static_cast<double>(icon_scale) * game_width / place_.width;
    to.width = static_cast<int>(from_width / size), to.height = static_cast<int>(from_height / size);
    to.left = place_.width + 2 * place_.wing - to.width;
    const auto count = static_cast<std::size_t>(to.width) * static_cast<std::size_t>(to.height);
    to.light.resize(count), to.cover.resize(count), to.lit.resize(count), to.number.resize(count);
    const auto columns = taps(to.width, from_width - to.width * size, size, from_width), rows = taps(to.height, 0, size, from_height);
    for (int y = 0; y < to.height; ++y) {
        for (int x = 0; x < to.width; ++x) {
            const auto &across = columns[static_cast<std::size_t>(x)], &down = rows[static_cast<std::size_t>(y)];
            float sum[3] = {};
            for (std::size_t v = 0; v < down.weights.size(); ++v) {
                for (std::size_t u = 0; u < across.weights.size(); ++u) {
                    const auto* from = &icons_[((static_cast<std::size_t>(down.first) + v) * from_width + static_cast<std::size_t>(across.first) + u) * 3];
                    const float weight = down.weights[v] * across.weights[u];
                    // Light counts as much as it covers.
                    sum[0] += weight * static_cast<float>(from[0]) * static_cast<float>(from[1]);
                    sum[1] += weight * static_cast<float>(from[1]);
                    sum[2] += weight * static_cast<float>(from[2]);
                }
            }
            const auto at = static_cast<std::size_t>(y * to.width + x);
            to.light[at] = static_cast<std::uint8_t>(sum[1] > 0 ? std::min(sum[0] / sum[1], 255.0f) : 0);
            to.cover[at] = static_cast<std::uint8_t>(sum[1]);
            to.lit[at] = static_cast<std::uint8_t>(sum[2]);
            to.number[at] = 255;
            const int column = icon_left + x * (game_width - icon_left) / to.width, row = y * icon_height / to.height;
            for (int i = 0; i < icon_count; ++i)
                if (icon_boxes[i].has(column, row)) to.number[at] = static_cast<std::uint8_t>(i);
        }
    }
}

Scenery::Rows Scenery::look(const std::uint8_t* pixels, const std::uint8_t* palette, const Pointer& pointer, const Place& place, const Share& share,
                            std::vector<std::uint8_t>& layer, const std::vector<std::uint8_t>* also_busy) {
    const int before = current_, over_before = over_, brightness_before = brightness_;
    const auto team_before = team_;
    const auto on_before = on_;
    const bool moved = !(place == place_);
    place_ = place;
    const auto numbers = find(pixels);
    const auto art = [&](int number) -> std::shared_ptr<Scaled> {
        const auto known = std::find_if(recent_.begin(), recent_.end(), [&](const auto& s) { return s->number == number && (unscaled_ || s->place == place); });
        if (known != recent_.end()) {
            std::rotate(recent_.begin(), known, known + 1);
        } else if (auto scaled = scale(number, place, share)) {
            recent_.insert(recent_.begin(), std::move(scaled));
            if (recent_.size() > (unscaled_ ? remembered_unscaled : remembered)) recent_.pop_back();
        } else {
            return nullptr;
        }
        return recent_.front();
    };
    current_ = numbers[0], over_ = numbers[1];
    if (current_ >= 0 && !light(pictures_[static_cast<std::size_t>(current_)], pixels, palette, true)) current_ = -1;
    if (current_ >= 0 && !(art_ = art(current_))) current_ = -1;
    if (current_ < 0 || (over_ >= 0 && !light(pictures_[static_cast<std::size_t>(over_)], pixels, palette, false))) over_ = -1;
    if (over_ >= 0 && !(over_art_ = art(over_))) over_ = -1;
    if (current_ < 0) art_ = nullptr;
    if (over_ < 0) over_art_ = nullptr;
    if (moved && !unscaled_) scale_icons();
    const auto frame_before = frame_art_;
    show_film(pixels, share);
    const bool known = current_ >= 0, icons = known && pictures_[static_cast<std::size_t>(current_)].icons;
    std::vector<std::uint8_t> busy;
    const auto visible_before = std::move(visible_);
    visible_.clear();
    const auto in_front_before = std::move(in_front_);
    in_front_.clear();
    const auto shift_before = std::move(shift_);
    shift_.clear();
    if (known) {
        compare(pictures_[static_cast<std::size_t>(current_)], pixels, pointer, share);
        if (current_ != before) on_ = {};
        arrange(pixels, palette, pointer, icons, layer);
        if (also_busy) busy = *also_busy;
        else busy.assign(game_width / cell * (game_height / cell), 0);
        const Box box = pointer_box(pointer.x, pointer.y);
        for (int y = 0; y < game_height; ++y) {
            auto line = drawn_.begin() + y * game_width;
            std::uint8_t without[game_width];
            std::copy_n(line, game_width, without);
            if (y >= box.top && y < box.bottom)
                for (int x = std::max(box.left, 0); x < std::min(box.right, game_width); ++x) without[x] = 0;
            for (int x = 0; x < game_width; ++x) busy[static_cast<std::size_t>(y / cell * (game_width / cell) + x / cell)] |= without[x];
        }
    }
    {
        const std::lock_guard lock(mutex_);
        busy_ = std::move(busy);
        has_icons_ = icons;
        wing_units_ = place.wing_units();
        rest_ = {};
        if (known && pictures_[static_cast<std::size_t>(current_)].rest_x)
            rest_.x = static_cast<int>(pictures_[static_cast<std::size_t>(current_)].rest_x), rest_.y = static_cast<int>(pictures_[static_cast<std::size_t>(current_)].rest_y);
    }
    if (moved || current_ != before || over_ != over_before || in_front_.size() != in_front_before.size() || visible_.size() != visible_before.size() ||
        shift_.size() != shift_before.size() || (known && (brightness_ != brightness_before || team_ != team_before)))
        return {0, game_height};
    Rows rows{0, 0};
    if (known) {
        const auto width = static_cast<std::ptrdiff_t>(visible_.size() / game_height);
        const auto equal = [](const auto& a, const auto& b, int y, std::ptrdiff_t w) { return std::equal(a.begin() + y * w, a.begin() + (y + 1) * w, b.begin() + y * w); };
        const auto same = [&](int y) {
            return equal(visible_, visible_before, y, width) && equal(in_front_, in_front_before, y, game_width) &&
                   (shift_.empty() || equal(shift_, shift_before, y, game_width));
        };
        rows.last = game_height;
        while (rows.first < rows.last && same(rows.first)) ++rows.first;
        while (rows.last > rows.first && same(rows.last - 1)) --rows.last;
        if (frame_art_ != frame_before) {
            if (unscaled_) return {0, game_height};
            // All of the film, a little more for the soft edges.
            for (const auto& art : {frame_before, frame_art_}) {
                if (!art) continue;
                const int top = std::max(art->box.top * game_height / place.height - 1, 0), bottom = std::min(art->box.bottom * game_height / place.height + 2, game_height);
                rows = rows.first < rows.last ? Rows{std::min(rows.first, top), std::max(rows.last, bottom)} : Rows{top, bottom};
            }
        }
        if (on_ != on_before) rows = {0, std::max(rows.last, icon_height)};
    }
    return rows;
}

const Scenery::Box& Scenery::icon_box(int number) { return icon_boxes[number]; }

Scenery::Layers Scenery::layers() const {
    Layers all{art_->unscaled, over_art_ ? over_art_->unscaled : nullptr, frame_art_ ? frame_art_->unscaled : nullptr, {}, visible_.data(),
               in_front_.data(), shift_.empty() ? nullptr : shift_.data(), pictures_[static_cast<std::size_t>(current_)].icons != 0, 0, brightness_, &team_};
    if (frame_art_) all.film_box = frame_art_->box;
    for (std::size_t i = 0; i < on_.size(); ++i) all.lit |= static_cast<unsigned>(on_[i]) << i;
    return all;
}

void Scenery::blend(std::uint32_t* row, int y) const {
    if (current_ < 0) return;
    const int full = place_.width + 2 * place_.wing;
    const auto& behind = *art_;
    const Scaled* film = frame_art_ && y >= frame_art_->box.top && y < frame_art_->box.bottom ? frame_art_.get() : nullptr;
    const bool icons = pictures_[static_cast<std::size_t>(current_)].icons && y < icon_art_.height;
    const auto begin = static_cast<std::size_t>(y) * static_cast<std::size_t>(full);
    // Position among the pixels of the layer, in 1/256.
    const int units = game_width + 2 * place_.wing_units();
    const int line = std::clamp(((2 * y + 1) * game_height * 128) / place_.height - 128, 0, (game_height - 1) * 256);
    const int below = line & 255;
    const auto* top = &visible_[static_cast<std::size_t>(line >> 8) * static_cast<std::size_t>(units)];
    const auto* bottom = line >> 8 < game_height - 1 ? top + units : top;
    const int more = place_.wing_units();
    // One of the maps of the game's pixels, at a place of the layer.
    const auto between = [&](const std::vector<std::uint8_t>& map, int left, int part) -> int {
        const auto u = static_cast<std::size_t>(std::clamp(left - more, 0, game_width - 1)), v = std::min<std::size_t>(u + 1, game_width - 1);
        const auto* upper = &map[static_cast<std::size_t>(line >> 8) * game_width];
        const auto* lower = line >> 8 < game_height - 1 ? upper + game_width : upper;
        return ((upper[u] * (256 - part) + upper[v] * part) * (256 - below) + (lower[u] * (256 - part) + lower[v] * part) * below) >> 16;
    };
    const auto colour_of = [this](const Scaled& scaled, std::size_t at, int* colour, int shift = 0) {
        const auto art = scaled.art[at];
        for (int c = 0; c < 3; ++c) colour[c] = static_cast<int>(art >> (16 - 8 * c) & 255) * brightness_ >> 8;
        if (scaled.mask.empty() || !scaled.mask[at]) return;
        const int much = scaled.mask[at];
        const auto& team = team_[static_cast<std::size_t>(std::clamp(scaled.shade[at] + shift, 0, 255))];
        for (std::size_t c = 0; c < 3; ++c) colour[c] = (colour[c] * (255 - much) + team[c] * much) / 255;
    };
    for (int x = 0; x < full; ++x) {
        const int column = std::clamp(((2 * x + 1) * units * 128) / full - 128, 0, (units - 1) * 256);
        const int left = column >> 8, right = std::min(left + 1, units - 1), part = column & 255;
        const int visible = ((top[left] * (256 - part) + top[right] * part) * (256 - below) + (bottom[left] * (256 - part) + bottom[right] * part) * below) >> 16;
        if (visible >= 254) continue;
        const int game[3] = {static_cast<int>(row[x] >> 16 & 255), static_cast<int>(row[x] >> 8 & 255), static_cast<int>(row[x] & 255)};
        int colour[3];
        const auto at = begin + static_cast<std::size_t>(x);
        if (film && x >= film->box.left && x < film->box.right)
            colour_of(*film, static_cast<std::size_t>(y - film->box.top) * static_cast<std::size_t>(film->box.right - film->box.left) + static_cast<std::size_t>(x - film->box.left), colour);
        else
            colour_of(behind, at, colour, shift_.empty() || left < more || left >= more + game_width ? 0 : between(shift_, left, part) - no_shift);
        const auto mix = [&colour](const int* other, int much) {
            for (int c = 0; c < 3; ++c) colour[c] = (colour[c] * (255 - much) + other[c] * much) / 255;
        };
        if (over_art_ && left >= more && left < more + game_width) {
            const int much = between(in_front_, left, part);
            if (much) {
                int other[3];
                colour_of(*over_art_, at, other);
                mix(other, much);
            }
        }
        if (icons && x >= icon_art_.left) {
            const auto icon = static_cast<std::size_t>(y * icon_art_.width + x - icon_art_.left);
            const auto number = icon_art_.number[icon];
            if (number < icon_count && on_[number]) {
                mix(game, icon_art_.lit[icon]);
            } else {
                const int light = icon_art_.light[icon] * brightness_ >> 8, grey[3] = {light, light, light};
                mix(grey, icon_art_.cover[icon]);
            }
        }
        if (visible) mix(game, visible);
        row[x] = static_cast<std::uint32_t>(colour[0] << 16 | colour[1] << 8 | colour[2]);
    }
}

Scenery::Box Scenery::pointer_box(int x, int y) { return ::pointer_box(x, y); }

Scenery::Spot Scenery::spot(int x, int y) {
    const std::lock_guard lock(mutex_);
    y = std::clamp(y, 0, game_height - 1);
    const auto plain_spot = [&] {
        parked_ = {};
        return Spot{{std::clamp(x, 0, game_width - 1), y, 0, 0}, true};
    };
    if (busy_.empty() || wing_units_ == 0) return plain_spot();
    if (has_icons_ && on_icons(x - wing_units_, y)) {
        parked_ = {};
        return {{x - wing_units_, y, wing_units_, 0}, true};
    }
    // Where the icons were, the game would still find them. Its pointer must not reach there either.
    const auto near_icons = [&](int at_x, int at_y) {
        const auto box = pointer_box(at_x, at_y);
        const auto meets = [&](const Box& b) { return box.left < b.right && box.right > b.left && box.top < b.bottom && box.bottom > b.top; };
        return has_icons_ && (meets(icon_row) || meets(icon_column));
    };
    if (x >= 0 && x < game_width && !near_icons(x, y)) return plain_spot();

    const auto free = [&](int at_x, int at_y) {
        const auto box = pointer_box(at_x, at_y);
        if (box.left < 0 || box.top < 0 || box.right > game_width || box.bottom > game_height || near_icons(at_x, at_y)) return false;
        for (int v = box.top / cell; v <= (box.bottom - 1) / cell; ++v)
            for (int u = box.left / cell; u <= (box.right - 1) / cell; ++u)
                if (busy_[static_cast<std::size_t>(v * (game_width / cell) + u)]) return false;
        return true;
    };
    // It stays in one place while the mouse is on a wing, or it would flicker.
    if (parked_.x < 0 || !free(parked_.x, parked_.y)) {
        parked_ = {};
        if (rest_.x >= 0 && free(rest_.x, rest_.y)) parked_ = rest_;
        const int column = x < game_width / 2 ? 8 : game_width - 32;
        for (int far = 0; far < game_height && parked_.x < 0; far += cell)
            for (const int at_y : {y + far, y - far})
                for (const int at_x : {column, column < game_width / 2 ? column + 60 : column - 60})
                    if (parked_.x < 0 && free(at_x, at_y)) parked_.x = at_x, parked_.y = at_y;
        if (parked_.x < 0) return {{std::clamp(x, 0, game_width - 1), y, 0, 0}, false};
    }
    return {{parked_.x, parked_.y, x - parked_.x, y - parked_.y}, false};
}
