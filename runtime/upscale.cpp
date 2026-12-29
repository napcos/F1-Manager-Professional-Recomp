#include "upscale.hpp"

#include <emmintrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace {
// Pixels are four floats from 0 to 1: blue, green, red and an unused one.
struct alignas(16) Pixel {
    float v[4];
};
__m128 load(const Pixel& p) { return _mm_load_ps(p.v); }


// A picture with a border, whose pixels repeat those at the edge.
constexpr int border = 3;
class Plane {
public:
    void resize(int width, int height) {
        width_ = width, height_ = height, row_ = width + 2 * border;
        pixels_.assign(static_cast<std::size_t>(row_) * static_cast<std::size_t>(height + 2 * border), Pixel{});
    }
    Pixel* row(int y) { return &pixels_[static_cast<std::size_t>(y + border) * static_cast<std::size_t>(row_) + border]; }
    const Pixel* row(int y) const { return const_cast<Plane*>(this)->row(y); }
    int width() const { return width_; }
    int height() const { return height_; }

    void repeat_sides(int y) {
        auto* p = row(y);
        for (int i = 1; i <= border; ++i) p[-i] = p[0], p[width_ - 1 + i] = p[width_ - 1];
    }
    void repeat_top_and_bottom() {
        for (int i = 1; i <= border; ++i) {
            std::copy_n(row(0) - border, row_, row(-i) - border);
            std::copy_n(row(height_ - 1) - border, row_, row(height_ - 1 + i) - border);
        }
    }

private:
    int width_ = 0, height_ = 0, row_ = 0;
    std::vector<Pixel> pixels_;
};

// Averages each pixel with those around it that have a similar colour.
void smooth_row(const Plane& from, Plane& to, int y) {
    constexpr float reach = 1 / 0.10f; // squared distance between colours that no longer count as similar
    static const auto nearness = [] {
        std::array<float, 25> n{};
        for (int i = 0; i < 25; ++i) {
            const int dx = i % 5 - 2, dy = i / 5 - 2;
            n[static_cast<std::size_t>(i)] = std::exp(-static_cast<float>(dx * dx + dy * dy) / 3);
        }
        return n;
    }();
    const Pixel* rows[5];
    for (int i = 0; i < 5; ++i) rows[i] = from.row(y + i - 2);
    auto* out = to.row(y);
    const __m128 one = _mm_set1_ps(1), scale = _mm_set1_ps(reach), zero = _mm_setzero_ps();
    for (int x = 0; x < from.width(); ++x) {
        const __m128 centre = load(rows[2][x]);
        __m128 sum = zero, weights = zero;
        for (int j = 0, i = 0; j < 5; ++j) {
            for (int dx = -2; dx <= 2; ++dx, ++i) {
                const __m128 colour = load(rows[j][x + dx]);
                __m128 d = _mm_sub_ps(colour, centre);
                d = _mm_mul_ps(d, d);
                d = _mm_add_ss(_mm_add_ss(d, _mm_shuffle_ps(d, d, 1)), _mm_shuffle_ps(d, d, 2));
                __m128 w = _mm_max_ss(_mm_sub_ss(one, _mm_mul_ss(d, scale)), zero);
                w = _mm_mul_ss(_mm_mul_ss(w, w), _mm_load_ss(&nearness[static_cast<std::size_t>(i)]));
                w = _mm_shuffle_ps(w, w, 0);
                weights = _mm_add_ps(weights, w);
                sum = _mm_add_ps(sum, _mm_mul_ps(colour, w));
            }
        }
        _mm_store_ps(out[x].v, _mm_div_ps(sum, weights));
    }
    to.repeat_sides(y);
}

// For each pixel the direction in which brightness changes (x, y), and how
// much this looks like an edge and not like a thin line or noise.
void edges_row(const Plane& from, Plane& to, int y) {
    const auto light = [](const Pixel& p) { return p.v[0] * 0.5f + p.v[1] + p.v[2] * 0.5f; };
    const Pixel *up = from.row(y - 1), *here = from.row(y), *down = from.row(y + 1);
    auto* out = to.row(y);
    const auto edge = [](float before, float centre, float after) {
        const float steepest = std::max(std::fabs(after - centre), std::fabs(centre - before));
        const float share = steepest > 0 ? std::min(std::fabs(after - before) / steepest, 1.0f) : 0.0f;
        return share * share;
    };
    for (int x = 0; x < from.width(); ++x) {
        const float a = light(up[x]), b = light(here[x - 1]), c = light(here[x]), d = light(here[x + 1]), e = light(down[x]);
        out[x] = {{d - b, e - a, edge(b, c, d) + edge(a, c, e), 0}};
    }
    to.repeat_sides(y);
}

struct Position {
    int whole;
    float part;
};
std::vector<Position> positions(int from, int to) {
    std::vector<Position> all(static_cast<std::size_t>(to));
    for (int i = 0; i < to; ++i) {
        const float at = (static_cast<float>(i) + 0.5f) * static_cast<float>(from) / static_cast<float>(to) - 0.5f;
        const float whole = std::floor(at);
        all[static_cast<std::size_t>(i)] = {static_cast<int>(whole), at - whole};
    }
    return all;
}

// One row of the large picture: a Lanczos-like filter over 12 pixels, turned
// and stretched along the edge.
void enlarge_row(const Plane& from, const Plane& edges, const std::vector<Position>& columns, Position line, Pixel* out) {
    const Pixel *r0 = from.row(line.whole - 1), *r1 = from.row(line.whole), *r2 = from.row(line.whole + 1), *r3 = from.row(line.whole + 2);
    const Pixel *e1 = edges.row(line.whole), *e2 = edges.row(line.whole + 1);
    const float py = line.part;
    for (const auto& [x, px] : columns) {
        const __m128 across = _mm_set1_ps(px), across_rest = _mm_set1_ps(1 - px);
        const __m128 edge = _mm_add_ps(
            _mm_mul_ps(_mm_add_ps(_mm_mul_ps(load(e1[x]), across_rest), _mm_mul_ps(load(e1[x + 1]), across)), _mm_set1_ps(1 - py)),
            _mm_mul_ps(_mm_add_ps(_mm_mul_ps(load(e2[x]), across_rest), _mm_mul_ps(load(e2[x + 1]), across)), _mm_set1_ps(py)));
        alignas(16) float g[4];
        _mm_store_ps(g, edge);
        float dx = g[0], dy = g[1];
        const float length = dx * dx + dy * dy;
        if (length < 1 / 32768.f) dx = 1, dy = 0;
        else {
            const float inverse = 1 / std::sqrt(length);
            dx *= inverse, dy *= inverse;
        }
        const float strength = g[2] * 0.5f * (g[2] * 0.5f);
        const float along = 1 + (1 / std::max(std::fabs(dx), std::fabs(dy)) - 1) * strength, across_edge = 1 - 0.5f * strength;
        const float lobe = 0.5f + (0.21f - 0.5f) * strength;

        const __m128 xx = _mm_set1_ps(dx * along), xy = _mm_set1_ps(dy * along);
        const __m128 yx = _mm_set1_ps(-dy * across_edge), yy = _mm_set1_ps(dx * across_edge);
        const __m128 lobes = _mm_set1_ps(lobe), limit = _mm_set1_ps(1 / lobe), one = _mm_set1_ps(1);
        const auto weights = [&](__m128 tx, __m128 ty) {
            const __m128 ox = _mm_sub_ps(tx, across), oy = _mm_sub_ps(ty, _mm_set1_ps(py));
            const __m128 vx = _mm_add_ps(_mm_mul_ps(ox, xx), _mm_mul_ps(oy, xy)), vy = _mm_add_ps(_mm_mul_ps(ox, yx), _mm_mul_ps(oy, yy));
            const __m128 d = _mm_min_ps(_mm_add_ps(_mm_mul_ps(vx, vx), _mm_mul_ps(vy, vy)), limit);
            __m128 base = _mm_sub_ps(_mm_mul_ps(_mm_set1_ps(0.4f), d), one), window = _mm_sub_ps(_mm_mul_ps(lobes, d), one);
            base = _mm_sub_ps(_mm_mul_ps(_mm_set1_ps(25 / 16.f), _mm_mul_ps(base, base)), _mm_set1_ps(9 / 16.f));
            return _mm_mul_ps(base, _mm_mul_ps(window, window));
        };
        const auto add = [](__m128 w, const Pixel& a, const Pixel& b, const Pixel& c, const Pixel& d) {
            return _mm_add_ps(_mm_add_ps(_mm_mul_ps(load(a), _mm_shuffle_ps(w, w, 0x00)), _mm_mul_ps(load(b), _mm_shuffle_ps(w, w, 0x55))),
                              _mm_add_ps(_mm_mul_ps(load(c), _mm_shuffle_ps(w, w, 0xaa)), _mm_mul_ps(load(d), _mm_shuffle_ps(w, w, 0xff))));
        };
        const __m128 w0 = weights(_mm_setr_ps(0, 1, 0, 1), _mm_setr_ps(-1, -1, 2, 2));
        const __m128 w1 = weights(_mm_setr_ps(-1, 0, 1, 2), _mm_setzero_ps()), w2 = weights(_mm_setr_ps(-1, 0, 1, 2), one);
        __m128 total = _mm_add_ps(_mm_add_ps(w0, w1), w2);
        total = _mm_add_ps(total, _mm_movehl_ps(total, total));
        total = _mm_add_ss(total, _mm_shuffle_ps(total, total, 1));
        __m128 colour = _mm_add_ps(add(w0, r0[x], r0[x + 1], r3[x], r3[x + 1]),
                                   _mm_add_ps(add(w1, r1[x - 1], r1[x], r1[x + 1], r1[x + 2]), add(w2, r2[x - 1], r2[x], r2[x + 1], r2[x + 2])));
        colour = _mm_div_ps(colour, _mm_shuffle_ps(total, total, 0));
        // No brighter or darker than the four pixels around, or edges get halos.
        const __m128 a = load(r1[x]), b = load(r1[x + 1]), c = load(r2[x]), d = load(r2[x + 1]);
        colour = _mm_max_ps(_mm_min_ps(_mm_min_ps(a, b), _mm_min_ps(c, d)), colour);
        colour = _mm_min_ps(_mm_max_ps(_mm_max_ps(a, b), _mm_max_ps(c, d)), colour);
        _mm_store_ps((out++)->v, colour);
    }
}

// Sharpens as much as the pixels around allow without leaving their range.
void sharpen_row(const Pixel* up, const Pixel* here, const Pixel* down, int width, std::uint32_t* out) {
    constexpr float strength = 0.9f;
    const __m128 four = _mm_set1_ps(4), tiny = _mm_set1_ps(1e-5f), one = _mm_set1_ps(1);
    for (int x = 0; x < width; ++x) {
        const __m128 a = load(up[x]), b = load(here[std::max(x - 1, 0)]), c = load(here[x]), d = load(here[std::min(x + 1, width - 1)]), e = load(down[x]);
        const __m128 lowest = _mm_min_ps(_mm_min_ps(a, b), _mm_min_ps(d, e)), highest = _mm_max_ps(_mm_max_ps(a, b), _mm_max_ps(d, e));
        const __m128 to_black = _mm_div_ps(_mm_min_ps(lowest, c), _mm_add_ps(_mm_mul_ps(four, highest), tiny));
        const __m128 to_white = _mm_div_ps(_mm_sub_ps(one, _mm_max_ps(highest, c)), _mm_add_ps(_mm_sub_ps(four, _mm_mul_ps(four, lowest)), tiny));
        alignas(16) float room[4];
        _mm_store_ps(room, _mm_min_ps(to_black, to_white));
        const float amount = -std::clamp(std::min({room[0], room[1], room[2]}), 0.0f, 0.1875f) * strength;
        const __m128 around = _mm_add_ps(_mm_add_ps(a, b), _mm_add_ps(d, e));
        __m128 colour = _mm_mul_ps(_mm_add_ps(_mm_mul_ps(around, _mm_set1_ps(amount)), c), _mm_set1_ps(255 / (4 * amount + 1)));
        const __m128i whole = _mm_cvtps_epi32(colour);
        const __m128i words = _mm_packs_epi32(whole, whole);
        out[x] = static_cast<std::uint32_t>(_mm_cvtsi128_si32(_mm_packus_epi16(words, words)));
    }
}
}

struct Upscaler::Work {
    struct Picture {
        std::vector<std::uint8_t> pixels;
        int width = 0, height = 0, wanted_width = 0, wanted_height = 0, wing = 0;
        Scenery* scenery = nullptr;
        std::vector<std::uint8_t> numbers, palette; // see Indexed
        Scenery::Pointer pointer;
        std::shared_ptr<const std::vector<DrawnSprite>> drawn;
        bool same_pointer(const Picture& o) const {
            const auto &a = pointer, &b = o.pointer;
            return a.right == b.right && a.down == b.down && a.x == b.x && a.y == b.y;
        }
        std::size_t row() const { return static_cast<std::size_t>((width * 3 + 3) & ~3); }
        bool same_shape(const Picture& o) const {
            return width == o.width && height == o.height && wanted_width == o.wanted_width && wanted_height == o.wanted_height && wing == o.wing;
        }
    };

    // Between the game and the first thread
    std::mutex mutex;
    std::condition_variable changed;
    Picture waiting, submitted;
    bool has_waiting = false, busy = false, stopping = false;

    // The finished picture
    std::mutex result_mutex;
    std::vector<std::uint32_t> result;
    int result_width = 0, result_height = 0, result_wing = 0, new_first = 0, new_last = 0;

    // Between the threads
    std::mutex pool_mutex;
    std::condition_variable pool_wake, pool_done;
    const std::function<void(int)>* job = nullptr;
    std::atomic<int> next_part{0};
    int parts = 0, active = 0;
    unsigned round = 0;
    bool pool_stopping = false;
    std::vector<std::thread> helpers;
    std::thread first;

    // Of the first thread
    Picture current;
    Plane source, smooth, edges;
    std::unique_ptr<SpriteLayer> sprites;
    std::vector<Position> columns, lines;

    explicit Work(std::shared_ptr<SpriteArt> large) {
        if (large) sprites = std::make_unique<SpriteLayer>(std::move(large));
        // The game itself needs a processor too.
        const int threads = std::clamp(static_cast<int>(std::thread::hardware_concurrency()) - 1, 1, 8);
        for (int i = 1; i < threads; ++i) helpers.emplace_back([this] { help(); });
        first = std::thread([this] { run(); });
    }

    ~Work() {
        {
            const std::lock_guard lock(mutex);
            stopping = true;
        }
        changed.notify_all();
        first.join();
        {
            const std::lock_guard lock(pool_mutex);
            pool_stopping = true;
        }
        pool_wake.notify_all();
        for (auto& helper : helpers) helper.join();
    }

    void help() {
        unsigned seen = 0;
        for (;;) {
            const std::function<void(int)>* mine;
            {
                std::unique_lock lock(pool_mutex);
                pool_wake.wait(lock, [&] { return pool_stopping || round != seen; });
                if (pool_stopping) return;
                seen = round;
                mine = job;
            }
            for (int i; (i = next_part++) < parts;) (*mine)(i);
            const std::lock_guard lock(pool_mutex);
            if (--active == 0) pool_done.notify_one();
        }
    }

    // Calls work with each number below count, on all threads.
    void share(int count, const std::function<void(int)>& work) {
        {
            const std::lock_guard lock(pool_mutex);
            job = &work;
            parts = count;
            next_part = 0;
            active = static_cast<int>(helpers.size());
            ++round;
        }
        pool_wake.notify_all();
        for (int i; (i = next_part++) < count;) work(i);
        std::unique_lock lock(pool_mutex);
        pool_done.wait(lock, [&] { return active == 0; });
    }

    void run() {
        for (;;) {
            Picture next;
            {
                std::unique_lock lock(mutex);
                busy = false;
                changed.notify_all();
                changed.wait(lock, [&] { return stopping || has_waiting; });
                if (stopping) return;
                next = std::move(waiting);
                has_waiting = false;
                busy = true;
            }
            enlarge(std::move(next));
        }
    }

    void enlarge(Picture next) {
        const int height = next.height;
        // From here on the picture includes the wings. Its rows go upwards.
        Scenery::Rows changed{0, 0};
        auto* scenery = next.numbers.empty() ? nullptr : next.scenery;
        const Scenery::Place place{next.wanted_width, next.wanted_height, next.wing};
        Scenery::Rows new_sprites{0, 0}; // from the top
        const bool with_sprites = sprites && !next.numbers.empty();
        if (sprites) {
            if (with_sprites) {
                new_sprites = take_sprites(next);
            } else if (showed_sprites) {
                new_sprites = {0, height};
            }
            showed_sprites = with_sprites && sprites->any();
        }
        if (scenery) {
            std::vector<std::uint8_t> layer;
            const auto rows = scenery->look(next.numbers.data(), next.palette.data(), next.pointer, place, [this](int count, const auto& work) { share(count, work); }, layer,
                                             with_sprites ? &sprites->busy() : nullptr);
            changed = {height - rows.last, height - rows.first};
            if (scenery->found()) {
                next.pixels = std::move(layer);
                next.width += 2 * place.wing_units();
            }
        }
        if (new_sprites.first < new_sprites.last) {
            const int first = height - new_sprites.last, last = height - new_sprites.first;
            changed = changed.first < changed.last ? Scenery::Rows{std::min(changed.first, first), std::max(changed.last, last)} : Scenery::Rows{first, last};
        }
        if (next.wing && !(scenery && scenery->found())) {
            Picture wide = next;
            const int side = (next.wing * next.width + next.wanted_width / 2) / next.wanted_width;
            wide.width += 2 * side;
            wide.pixels.assign(wide.row() * static_cast<std::size_t>(height), 0);
            for (int y = 0; y < height; ++y)
                std::copy_n(&next.pixels[static_cast<std::size_t>(y) * next.row()], next.width * 3,
                            &wide.pixels[static_cast<std::size_t>(y) * wide.row() + static_cast<std::size_t>(side) * 3]);
            next = std::move(wide);
        }
        next.wanted_width += 2 * next.wing;
        const bool replaced = scenery && scenery->found();
        if (replaced != was_replaced) changed = {0, height};
        was_replaced = replaced;
        int first_row = 0, last_row = height; // that differ from the last picture
        if (next.same_shape(current)) {
            const auto same = [&](int y) {
                const auto at = static_cast<std::ptrdiff_t>(static_cast<std::size_t>(y) * next.row());
                return std::equal(next.pixels.begin() + at, next.pixels.begin() + at + static_cast<std::ptrdiff_t>(next.row()), current.pixels.begin() + at);
            };
            while (first_row < height && same(first_row)) ++first_row;
            if (first_row == height && changed.first >= changed.last) return;
            while (last_row > first_row && same(last_row - 1)) --last_row;
            if (first_row == height) first_row = changed.first, last_row = changed.last;
            else if (changed.first < changed.last) first_row = std::min(first_row, changed.first), last_row = std::max(last_row, changed.last);
        } else {
            source.resize(next.width, height);
            smooth.resize(next.width, height);
            edges.resize(next.width, height);
            columns = positions(next.width, next.wanted_width);
            lines = positions(height, next.wanted_height);
        }
        current = std::move(next);

        for (int y = first_row; y < last_row; ++y) {
            const auto* from = &current.pixels[static_cast<std::size_t>(y) * current.row()];
            auto* to = source.row(y);
            for (int x = 0; x < current.width; ++x, from += 3)
                for (int c = 0; c < 3; ++c) to[x].v[c] = static_cast<float>(from[c]) / 255;
            source.repeat_sides(y);
        }
        source.repeat_top_and_bottom();
        // Each step also changes the rows that look at a changed one.
        const auto rows = [&](int margin, const std::function<void(int)>& work) {
            const int from = std::max(first_row - margin, 0), to = std::min(last_row + margin, height);
            constexpr int together = 8;
            share((to - from + together - 1) / together, [&](int part) {
                for (int y = from + part * together; y < std::min(from + (part + 1) * together, to); ++y) work(y);
            });
        };
        rows(2, [&](int y) { smooth_row(source, smooth, y); });
        smooth.repeat_top_and_bottom();
        rows(3, [&](int y) { edges_row(smooth, edges, y); });
        edges.repeat_top_and_bottom();

        const int width = current.wanted_width, wanted = current.wanted_height;
        const auto touched = [&](int line) {
            const int at = lines[static_cast<std::size_t>(line)].whole;
            return at + 2 >= first_row - 3 && at - 1 < last_row + 3;
        };
        int from = 0, to = wanted;
        while (from < to && !touched(from)) ++from;
        while (to > from && !touched(to - 1)) --to;
        from = std::max(from - 1, 0), to = std::min(to + 1, wanted); // sharpening looks one further

        const auto size = static_cast<std::size_t>(width) * static_cast<std::size_t>(wanted);
        if (finished.size() != size) finished.assign(size, 0);
        constexpr int together = 16;
        share((to - from + together - 1) / together, [&](int part) {
            thread_local std::vector<Pixel> large;
            large.resize(static_cast<std::size_t>(width) * (together + 2));
            const int begin = from + part * together, end = std::min(begin + together, to);
            const auto line = [&](int y) { return &large[static_cast<std::size_t>(y - begin + 1) * static_cast<std::size_t>(width)]; };
            for (int y = begin - 1; y <= end; ++y)
                enlarge_row(smooth, edges, columns, lines[static_cast<std::size_t>(std::clamp(y, 0, wanted - 1))], line(y));
            for (int y = begin; y < end; ++y) {
                auto* out = &finished[static_cast<std::size_t>(y) * static_cast<std::size_t>(width)];
                sharpen_row(line(y - 1), line(y), line(y + 1), width, out);
                if (replaced) scenery->blend(out, wanted - 1 - y);
                if (showed_sprites) sprites->blend(out, wanted - 1 - y, place);
            }
        });

        const std::lock_guard lock(result_mutex);
        if (result_width != width || result_height != wanted || result_wing != current.wing) {
            result.assign(size, 0);
            result_width = width, result_height = wanted, result_wing = current.wing;
            from = 0, to = wanted;
            new_first = new_last = 0;
        }
        const auto begin = static_cast<std::ptrdiff_t>(from) * width, end = static_cast<std::ptrdiff_t>(to) * width;
        std::copy(finished.begin() + begin, finished.begin() + end, result.begin() + begin);
        new_first = new_first == new_last ? from : std::min(new_first, from);
        new_last = std::max(new_last, to);
    }
    std::vector<std::uint32_t> finished;
    bool was_replaced = false, showed_sprites = false;

    // Takes the images with large ones out of the picture. Returns which rows of large ones changed.
    Scenery::Rows take_sprites(Picture& picture) {
        const auto before = picture.numbers;
        sprites->look(picture.numbers, picture.palette.data(), picture.pointer, picture.drawn);
        const auto width = static_cast<std::size_t>(picture.width), height = static_cast<std::size_t>(picture.height);
        for (std::size_t y = 0; y < height; ++y)
            for (std::size_t x = 0; x < width; ++x)
                if (const auto number = picture.numbers[y * width + x]; number != before[y * width + x])
                    for (std::size_t c = 0; c < 3; ++c)
                        picture.pixels[(height - 1 - y) * picture.row() + x * 3 + c] = static_cast<std::uint8_t>(picture.palette[number * std::size_t{3} + 2 - c] * 255 / 63);
        Scenery::Rows rows{0, 0};
        const auto& changed = sprites->changed();
        for (int at = 0; at < static_cast<int>(changed.size()); ++at) {
            if (!changed[static_cast<std::size_t>(at)]) continue;
            const int top = at / SpriteLayer::tiles_across * SpriteLayer::tile;
            if (rows.first == rows.last) rows.first = std::max(top - 1, 0);
            rows.last = std::min(top + SpriteLayer::tile + 1, Scenery::game_height);
        }
        return rows;
    }
};

Upscaler::Upscaler(std::shared_ptr<SpriteArt> sprites) : work_(std::make_unique<Work>(std::move(sprites))) {}
Upscaler::~Upscaler() = default;

void Upscaler::submit(const std::uint8_t* pixels, int width, int height, int wanted_width, int wanted_height, int wing,
                      Scenery* scenery, const Indexed* indexed) {
    if (width < 1 || height < 1 || wanted_width < 1 || wanted_height < 1) return;
    Work::Picture next;
    next.width = width, next.height = height, next.wanted_width = wanted_width, next.wanted_height = wanted_height, next.wing = wing;
    const auto size = next.row() * static_cast<std::size_t>(height);
    auto& last = work_->submitted;
    const bool known_size = indexed && width == Scenery::game_width && height == Scenery::game_height;
    if (scenery && known_size) next.scenery = scenery;
    if (known_size) {
        next.pointer = indexed->pointer;
        next.drawn = indexed->drawn;
    }
    if (last.same_shape(next) && last.scenery == next.scenery && last.same_pointer(next) && std::equal(last.pixels.begin(), last.pixels.end(), pixels)) return;
    if (known_size) {
        next.numbers.assign(indexed->pixels, indexed->pixels + width * height);
        next.palette.assign(indexed->palette, indexed->palette + 768);
    }
    next.pixels.assign(pixels, pixels + size);
    last = next;
    {
        const std::lock_guard lock(work_->mutex);
        work_->waiting = std::move(next);
        work_->has_waiting = true;
    }
    work_->changed.notify_all();
}

bool Upscaler::collect(const std::function<void(const Result&)>& use) {
    const std::unique_lock lock(work_->result_mutex, std::try_to_lock);
    if (!lock || work_->new_first == work_->new_last) return false;
    use({work_->result.data(), work_->result_width, work_->result_height, work_->new_first, work_->new_last, work_->result_wing});
    work_->new_first = work_->new_last = 0;
    return true;
}

void Upscaler::wait() {
    std::unique_lock lock(work_->mutex);
    work_->changed.wait(lock, [&] { return !work_->has_waiting && !work_->busy; });
}
