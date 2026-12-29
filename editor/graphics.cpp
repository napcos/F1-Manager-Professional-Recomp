#include "graphics.hpp"

#include "recomp/language.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <stdexcept>

using recomp::tr;
namespace editor {
namespace {
constexpr char user_name[] = "USER_I.RSC", main_name[] = "F1_I.RSC", sponsors_name[] = "DATA97_I/SPONSOR.DAT";
constexpr std::uint32_t user_size = 3185322;
constexpr std::uint32_t engine_size = 20 + 298 * 194; // of a large picture of an engine, with its numbers
constexpr int engine_logo_of[Graphics::engines] = {6, 0, 0, 7, 3, 2, 6, 4, 5, 1}; // as in the game's program
constexpr int large = LargePictures::scale;
constexpr std::uint32_t team_colour_size = 1544;
constexpr int flat_sponsors = 4, flat_size = 50; // of the 60 pictures of a sponsor, the first ones, seen from the front
constexpr std::uint32_t sponsor_record = 432, sponsor_table = 0xc0;

// Where a sticker is in its picture: the corners, clockwise from the top left
// one of the logo, in tenths of a pixel, and how light it is there, in percent.
struct Sticker {
    int corners[4][2];
    int light;
};
constexpr Sticker stickers[] = {
    {{{40, 577}, {645, 0}, {795, 137}, {259, 651}}, 75}, {{{-9, -8}, {517, 166}, {465, 269}, {76, 151}}, 59},
    {{{12, 42}, {331, 141}, {364, 217}, {62, 123}}, 59}, {{{5, 7}, {306, 98}, {341, 181}, {46, 87}}, 58},
    {{{28, 46}, {171, 90}, {187, 134}, {42, 87}}, 55}, {{{13, 35}, {214, 97}, {234, 145}, {54, 87}}, 53},
    {{{2, 75}, {894, 237}, {804, 447}, {105, 268}}, 55}, {{{-6, 49}, {557, 239}, {546, 412}, {6, 222}}, 84},
    {{{145, 25}, {774, 348}, {635, 485}, {8, 144}}, 92}, {{{222, 167}, {158, 399}, {53, 363}, {137, 131}}, 67},
    {{{37, 517}, {175, -18}, {349, -2}, {177, 565}}, 83}, {{{17, 6}, {604, 204}, {573, 292}, {-3, 94}}, 33},
    {{{91, 19}, {736, 23}, {766, 154}, {75, 122}}, 55}, {{{-6, 36}, {542, 148}, {511, 227}, {15, 127}}, 55},
    {{{54, 274}, {219, 8}, {321, 32}, {186, 318}}, 92}, {{{1, 250}, {149, -5}, {257, 24}, {131, 297}}, 90},
    {{{80, 251}, {198, 16}, {292, 43}, {188, 289}}, 92}, {{{61, 252}, {167, 18}, {278, 65}, {188, 307}}, 100},
    {{{78, 224}, {152, 31}, {242, 70}, {175, 260}}, 100}, {{{58, 183}, {112, 27}, {186, 65}, {143, 212}}, 80},
    {{{15, 60}, {286, 128}, {270, 191}, {5, 124}}, 47}, {{{10, 15}, {451, 110}, {445, 174}, {-3, 79}}, 40},
    {{{2, 54}, {231, 164}, {231, 251}, {9, 144}}, 89}, {{{5, 33}, {357, 153}, {344, 208}, {6, 88}}, 94},
    {{{24, 17}, {407, 135}, {374, 228}, {3, 106}}, 100}, {{{3, 132}, {370, 4}, {416, 81}, {41, 208}}, 96},
    {{{0, 39}, {282, 99}, {282, 147}, {-2, 86}}, 55}, {{{8, 23}, {337, 141}, {338, 176}, {-3, 50}}, 53},
    {{{-1, 82}, {424, 18}, {383, 64}, {99, 103}}, 44}, {{{16, 1}, {477, 11}, {456, 168}, {-2, 160}}, 100},
    {{{1, 94}, {65, 62}, {77, 137}, {4, 173}}, 99}, {{{81, 171}, {245, 54}, {240, 177}, {45, 276}}, 40},
    {{{5, 145}, {185, 40}, {255, 160}, {85, 265}}, 46}, {{{5, 47}, {423, 43}, {420, 182}, {-5, 175}}, 62},
    {{{38, 100}, {137, 187}, {98, 279}, {10, 141}}, 55}, {{{1, 74}, {197, 226}, {180, 296}, {28, 149}}, 59},
    {{{13, 80}, {122, 152}, {117, 231}, {31, 144}}, 55}, {{{-30, 39}, {493, 138}, {462, 193}, {82, 117}}, 50},
    {{{45, 91}, {265, 33}, {227, 101}, {15, 153}}, 27}, {{{6, 17}, {343, 11}, {363, 54}, {17, 60}}, 99},
    {{{9, 5}, {574, 1}, {566, 152}, {4, 152}}, 100}, {{{3, 398}, {72, -23}, {184, 24}, {111, 432}}, 100},
    {{{-1, 137}, {325, -7}, {393, 110}, {64, 254}}, 100}, {{{6, 56}, {199, 56}, {203, 129}, {4, 127}}, 100},
    {{{-4, 6}, {199, 5}, {198, 108}, {0, 109}}, 100}, {{{0, 60}, {209, 60}, {209, 179}, {0, 179}}, 100},
    {{{16, 104}, {188, 62}, {205, 137}, {28, 177}}, 100}, {{{56, 12}, {219, 56}, {171, 127}, {5, 83}}, 100},
    {{{46, 5}, {218, 219}, {179, 265}, {4, 48}}, 100}, {{{18, 155}, {186, -7}, {222, 29}, {43, 201}}, 100},
    {{{2, 14}, {177, 12}, {179, 90}, {-2, 90}}, 100}, {{{4, 7}, {293, 4}, {288, 86}, {4, 86}}, 100}, {{{21, 16}, {305, 22}, {289, 83}, {4, 77}}, 100},
    {{{4, 23}, {291, 15}, {308, 73}, {22, 84}}, 100}, {{{16, 14}, {300, 22}, {283, 81}, {-1, 73}}, 100},
    {{{5, 20}, {287, 14}, {310, 74}, {15, 78}}, 100},
};
static_assert(std::size(stickers) == Graphics::sponsor_offsets - flat_sponsors);
// Many sponsors of the disc have two logos, a square and a wide one. These are
// the pictures of the 60 where nearly all of them show the square one.
constexpr std::size_t square_places[] = {8, 9, 13, 20, 22, 23, 24, 34, 38, 39, 47, 50};
bool is_wide_place(std::size_t sticker) { return std::find(std::begin(square_places), std::end(square_places), sticker + flat_sponsors) == std::end(square_places); }

[[noreturn]] void unknown() { throw std::runtime_error(tr("I file grafici del gioco non sono quelli che conosco", "The game's graphics files are not those I know")); }

std::uint32_t word(const Bytes& file, std::uint64_t at) {
    if (at + 4 > file.size()) unknown();
    return file[at] | std::uint32_t{file[at + 1]} << 8 | std::uint32_t{file[at + 2]} << 16 | std::uint32_t{file[at + 3]} << 24;
}
void add_word(Bytes& file, std::uint32_t value) {
    for (int shift = 0; shift < 32; shift += 8) file.push_back(static_cast<std::uint8_t>(value >> shift));
}

// The game's format: four numbers (kind, width, height, frames), then each
// frame after its size. Kind 1 has plain numbers of colours. In kind 0 a zero
// and a count stand for so many pixels with nothing.
struct Header {
    std::uint32_t kind, width, height, frames;
};
Header header(const Bytes& file, std::uint64_t at) {
    const Header h{word(file, at), word(file, at + 4), word(file, at + 8), word(file, at + 12)};
    if (h.kind > 1 || !h.width || h.width > 2048 || !h.height || h.height > 2048 || !h.frames || h.frames > 2000) unknown();
    return h;
}

Palette palette_at(const Bytes& file, std::uint32_t at, int most) {
    if (at + std::uint64_t{768} > file.size()) unknown();
    Palette palette;
    for (std::size_t i = 0; i < 768; ++i) palette[i / 3][i % 3] = static_cast<std::uint8_t>(std::min<int>(file[at + i], most) * 255 / most);
    return palette;
}

// "numbers" of a sticker, with -1 where there is nothing.
std::vector<int> unpack(const Bytes& file, std::uint32_t offset, Header& h) {
    h = header(file, offset);
    const auto size = word(file, offset + 16);
    std::uint64_t at = offset + 20;
    if (at + size > file.size()) unknown();
    std::vector<int> numbers(static_cast<std::size_t>(h.width) * h.height, -1);
    if (h.kind == 1) {
        if (size != numbers.size()) unknown();
        std::copy_n(&file[at], size, numbers.begin());
        return numbers;
    }
    const auto end = at + size;
    for (std::size_t to = 0; at < end && to < numbers.size();) {
        if (file[at]) numbers[to++] = file[at++];
        else if (at + 1 < end) to += file[at + 1], at += 2;
        else break;
    }
    return numbers;
}

void add_packed(Bytes& file, const std::vector<int>& numbers, int width, int height) {
    for (const int value : {0, width, height, 1}) add_word(file, static_cast<std::uint32_t>(value));
    Bytes packed;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width;) {
            const int number = numbers[static_cast<std::size_t>(y * width + x)];
            if (number >= 0) {
                packed.push_back(static_cast<std::uint8_t>(number));
                ++x;
                continue;
            }
            int count = 0;
            while (x < width && count < 255 && numbers[static_cast<std::size_t>(y * width + x)] < 0) ++x, ++count;
            packed.push_back(0);
            packed.push_back(static_cast<std::uint8_t>(count));
        }
    }
    add_word(file, static_cast<std::uint32_t>(packed.size()));
    file.insert(file.end(), packed.begin(), packed.end());
}

// The largest size with the shape of a picture inside a room.
void fit(const Picture& picture, double room_width, double room_height, double& width, double& height) {
    const double scale = std::min(room_width / picture.width, room_height / picture.height);
    width = picture.width * scale, height = picture.height * scale;
}

Picture darker(Picture picture, double light) {
    if (light < 1)
        for (std::size_t i = 0; i < picture.pixels.size(); ++i)
            if (i % 4 != 3) picture.pixels[i] = static_cast<std::uint8_t>(picture.pixels[i] * light + 0.5);
    return picture;
}
Picture with_colours(const std::uint8_t* numbers, int width, int height, const Palette& palette, bool holes = false) {
    Picture out(width, height);
    for (std::size_t k = 0; k < out.pixels.size(); ++k) out.pixels[k] = k % 4 == 3 ? (holes && !numbers[k / 4] ? 0 : 255) : palette[numbers[k / 4]][k % 4];
    return out;
}
// Puts a picture on another one.
void lay(Picture& below, const Picture& picture, int left, int top) {
    for (int y = 0; y < picture.height; ++y)
        for (int x = 0; x < picture.width; ++x) {
            const auto* from = picture.at(x, y);
            auto* to = below.at(left + x, top + y);
            const int rest = to[3] * (255 - from[3]) / 255, all = from[3] + rest;
            if (!all) continue;
            for (int c = 0; c < 3; ++c) to[c] = static_cast<std::uint8_t>((from[c] * from[3] + to[c] * rest + all / 2) / all);
            to[3] = static_cast<std::uint8_t>(all);
        }
}

// From places in a picture to places on the logo, both 0 to 1 there, for a
// logo with these corners.
class Perspective {
public:
    explicit Perspective(const int (&corners)[4][2]) {
        double x[4], y[4];
        for (int i = 0; i < 4; ++i) x[i] = corners[i][0] / 10.0, y[i] = corners[i][1] / 10.0;
        const double dx1 = x[1] - x[2], dx2 = x[3] - x[2], sx = x[0] - x[1] + x[2] - x[3];
        const double dy1 = y[1] - y[2], dy2 = y[3] - y[2], sy = y[0] - y[1] + y[2] - y[3];
        const double all = dx1 * dy2 - dx2 * dy1, g = (sx * dy2 - dx2 * sy) / all, h = (dx1 * sy - sx * dy1) / all;
        const double a = x[1] - x[0] + g * x[1], b = x[3] - x[0] + h * x[3], c = x[0];
        const double d = y[1] - y[0] + g * y[1], e = y[3] - y[0] + h * y[3], f = y[0];
        const double inverse[9] = {e - f * h, c * h - b, b * f - c * e, f * g - d, a - c * g, c * d - a * f, d * h - e * g, b * g - a * h, a * e - b * d};
        std::copy(std::begin(inverse), std::end(inverse), m_);
    }
    void operator()(double x, double y, double& u, double& v) const {
        const double w = m_[6] * x + m_[7] * y + m_[8];
        u = (m_[0] * x + m_[1] * y + m_[2]) / w, v = (m_[3] * x + m_[4] * y + m_[5]) / w;
    }

private:
    double m_[9];
};
// The other way: from places on the logo to places in the picture, between and
// beyond the corners.
class Seen {
public:
    explicit Seen(const int (&corners)[4][2]) {
        double x[4], y[4];
        for (int i = 0; i < 4; ++i) x[i] = corners[i][0] / 10.0, y[i] = corners[i][1] / 10.0;
        const double dx1 = x[1] - x[2], dx2 = x[3] - x[2], sx = x[0] - x[1] + x[2] - x[3];
        const double dy1 = y[1] - y[2], dy2 = y[3] - y[2], sy = y[0] - y[1] + y[2] - y[3];
        const double all = dx1 * dy2 - dx2 * dy1, g = (sx * dy2 - dx2 * sy) / all, h = (dx1 * sy - sx * dy1) / all;
        const double m[9] = {x[1] - x[0] + g * x[1], x[3] - x[0] + h * x[3], x[0], y[1] - y[0] + g * y[1], y[3] - y[0] + h * y[3], y[0], g, h, 1};
        std::copy(std::begin(m), std::end(m), m_);
    }
    bool operator()(double u, double v, double& x, double& y) const {
        const double w = m_[6] * u + m_[7] * v + m_[8];
        x = (m_[0] * u + m_[1] * v + m_[2]) / w, y = (m_[3] * u + m_[4] * v + m_[5]) / w;
        return w > 0.2;
    }

private:
    double m_[9];
};

// Where a logo goes on a sticker, in the measures of its corners. Those are of
// wide logos; "room" has the places that any logo of the disc uses, which is
// more for logos that are not as wide.
struct Spot {
    double left, top, width, height;
};
constexpr double corners_shape = 3.7; // width by height of what has these corners, seen from the front
Spot spot_for(const Seen& seen, const std::vector<bool>& room, int width, int height, double shape) {
    const auto fits = [&](const Spot& spot) {
        constexpr int steps = 14;
        int outside = 0;
        for (int i = 0; i < steps * steps; ++i) {
            double x, y;
            if (!seen(spot.left + spot.width * (i % steps + 0.5) / steps, spot.top + spot.height * (i / steps + 0.5) / steps, x, y)) return false;
            if (x >= 0 && y >= 0 && x < width && y < height && room[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)]) continue;
            if (++outside > steps * steps * 4 / 100) return false;
        }
        return true;
    };
    const auto spot = [&](double size, double x, double y) {
        const double w = size, h = size * corners_shape / shape;
        return Spot{x - w / 2, y - h / 2, w, h};
    };
    // The largest one, and of those the one nearest to the middle.
    const double inside_corners = std::min(1.0, shape / corners_shape);
    for (double size = 1.1; size > inside_corners; size -= 0.02) {
        std::optional<Spot> best;
        double nearest = 1e9;
        for (int i = -10; i <= 10; ++i)
            for (int k = -10; k <= 10; ++k) {
                const double x = i * 0.02, y = k * 0.08, far = x * x * corners_shape * corners_shape + y * y;
                if (far < nearest && fits(spot(size, 0.5 + x, 0.5 + y))) best = spot(size, 0.5 + x, 0.5 + y), nearest = far;
            }
        if (best) return *best;
    }
    return spot(inside_corners, 0.5, 0.5);
}
}

// The English pictures have other texts and so other sizes, but the same order.
const Graphics::Layout& Graphics::layout(const GameFiles& files) {
    static constexpr Layout italian{35262287, 0xeefb5c, 10363058, {0xa41484, 0x17d198e, 0x217cb9a}, {0xb0d878, 0x17eefae}, 0x52e218, 0x43b9be, 0x12b41d4, 0xe99344, 0x706ecf, 0xabfa19, 0x142e72c, 0x1032229};
    static constexpr Layout english{35094831, 0xed292e, 10260143, {0xa26910, 0x17ac0bb, 0x2153d72}, {0xaf2c1e, 0x17c96db}, 0x529735, 0x4376b8, 0x12926bd, 0xe7c621, 0x6ffa28, 0xaa4ea5, 0x140c3e7, 0x1014d3a};
    return files.english() ? english : italian;
}

Graphics::Graphics(GameFiles& files) : files_(files), user_(files.read(user_name)), user_original_(files.original(user_name)), main_(files.read(main_name)), large_(files.large_pictures()) {
    if (user_original_.size() != user_size || user_.size() != user_size || main_.size() < layout(files).size) unknown();
    for (std::uint32_t at = 64; at < user_size;) {
        const auto h = header(user_original_, at);
        Image image{static_cast<int>(h.width), static_cast<int>(h.height), {}};
        at += 16;
        for (std::uint32_t i = 0; i < h.frames; ++i) {
            const auto size = word(user_original_, at);
            if (size > user_size - at - 4 || (h.kind == 1 && size != h.width * h.height)) unknown();
            image.frames.push_back(at + 4);
            at += 4 + size;
        }
        images_.push_back(std::move(image));
    }
    if (images_.size() != 483) unknown();
    const auto& at = layout(files);
    office_ = palette_at(main_, at.office, 255);
    contract_ = palette_at(main_, at.contract, 255);
    sketch_ = palette_at(main_, at.sketch, 255);
    garage_ = palette_at(main_, at.garage, 255);
    talk_ = palette_at(main_, at.talk, 255);
    start_ = palette_at(main_, at.start, 255);
    car_ = palette_at(main_, at.car, 255);
    film_ = palette_at(main_, at.film, 63);

    const auto table = files.original(sponsors_name);
    for (std::uint32_t i = 0; i < sponsors; ++i)
        for (std::uint32_t k = 0; k < sponsor_offsets; ++k) all_sponsors_.push_back(word(table, i * sponsor_record + sponsor_table + k * 4));
    for (std::size_t i = 0; i < all_sponsors_.size(); ++i) {
        if (i % sponsor_offsets < flat_sponsors) continue;
        Header h;
        const auto numbers = unpack(main_, all_sponsors_[i], h);
        auto& room = sticker_rooms_[i % sponsor_offsets - flat_sponsors];
        room.resize(numbers.size());
        if (header(main_, all_sponsors_[i % sponsor_offsets]).width != h.width) unknown();
        for (std::size_t k = 0; k < std::min(numbers.size(), room.size()); ++k) {
            if (numbers[k] >= 0) room[k] = true;
            if (numbers[k] > 0) sticker_colours_[static_cast<std::size_t>(numbers[k])] = true;
        }
    }
}

Graphics::Places Graphics::driver_places(int n) const {
    return {{n, 0, &office_}, {60 + n, 0, &contract_}, {120 + n, 0, &sketch_}, {180 + n, 0, &garage_}, {240 + n, 0, &talk_}, {300, n, &start_, 0.9}};
}
Graphics::Places Graphics::engineer_places(int n) const { return {{377 + n, 0, &office_}, {301 + n, 0, &contract_}, {453, n, &office_}}; }
Graphics::Places Graphics::logo_places(int n) const {
    return {{454 + n, 0, &office_}, {454 + n, 1, &office_, 0.68}, {474, n, &garage_},        {475, n, &sketch_},
            {476, 2 * n, &start_},  {476, 2 * n + 1, &start_, 0.68}, {480, n, &film_}, {482, n, &start_}};
}
Graphics::Places Graphics::framed_logo_places(int n) const {
    return {n < 12 ? Place{478, n, &start_} : Place{479, n - 12, &start_}, {477, n, &start_}, {481, n, &film_}};
}

Picture Graphics::show(const Place& place) const {
    const auto& i = image(place.image);
    return with_colours(&user_[i.frames[static_cast<std::size_t>(place.frame)]], i.width, i.height, *place.palette);
}
Picture Graphics::show(const std::string& owner, const Place& place) const {
    const auto& i = image(place.image);
    if (auto own = large_.find(owner, &user_[i.frames[static_cast<std::size_t>(place.frame)]], i.width, i.height)) return *own;
    return show(place);
}

// Those that the game itself uses in pictures of this kind: it changes some
// others while it runs.
Colours Graphics::colours_of(const Place& place) const {
    Colours usable{};
    const auto look = [&](const Image& i, std::size_t frame) {
        const auto start = i.frames[frame];
        for (int k = 0; k < i.width * i.height; ++k) usable[user_original_[start + static_cast<std::uint32_t>(k)]] = true;
    };
    const auto& i = image(place.image);
    if (i.frames.size() > 2) {
        for (std::size_t frame = 0; frame < i.frames.size(); ++frame) look(i, frame);
        return usable;
    }
    const int starts[] = {0, 60, 120, 180, 240, 301, 377, 454}, counts[] = {drivers, drivers, drivers, drivers, drivers, engineers, engineers, teams};
    for (std::size_t group = 0; group < std::size(starts); ++group)
        if (place.image >= starts[group] && place.image < starts[group] + counts[group])
            for (int k = 0; k < counts[group]; ++k) look(image(starts[group] + k), static_cast<std::size_t>(place.frame));
    return usable;
}

void Graphics::put(const Place& place, const std::vector<std::uint8_t>& numbers) {
    std::copy(numbers.begin(), numbers.end(), user_.begin() + image(place.image).frames[static_cast<std::size_t>(place.frame)]);
    user_changed_ = true;
}
void Graphics::put(const Place& place, const Picture& picture, const Colours& usable, Entries& all) {
    const auto& i = image(place.image);
    const auto numbers = to_palette(resized(picture, i.width, i.height), *place.palette, usable, place.light);
    put(place, numbers);
    all.push_back(LargePictures::entry(numbers.data(), i.width, i.height, *place.palette, darker(resized(picture, i.width * large, i.height * large), place.light)));
}
void Graphics::restore(const Places& places) {
    for (const auto& place : places) {
        const auto& i = image(place.image);
        const auto start = i.frames[static_cast<std::size_t>(place.frame)];
        std::copy_n(user_original_.begin() + start, i.width * i.height, user_.begin() + start);
    }
    user_changed_ = true;
}

namespace {
std::string owned_by(const char* kind, int number) { return kind + ("-" + std::to_string(number)); }
}
std::string Graphics::sponsor_owner(int number) { return owned_by("sponsor", number); }
std::string Graphics::wide_sponsor_owner(int number) { return owned_by("sponsor-largo", number); }
void Graphics::restore_sponsor(int number) {
    large_.remove(sponsor_owner(number));
    large_.remove(wide_sponsor_owner(number));
}
Picture Graphics::driver(int number) const { return show(owned_by("pilota", number), driver_places(number)[0]); }
Picture Graphics::engineer(int number) const { return show(owned_by("ingegnere", number), engineer_places(number)[0]); }
void Graphics::set_driver(int number, const Picture& picture) {
    const auto portrait = cropped(flattened(picture), 1, 0.3); // a face is in the upper half
    Entries all;
    for (const auto& place : driver_places(number)) put(place, portrait, colours_of(place), all);
    large_.set(owned_by("pilota", number), std::move(all));
}
void Graphics::set_engineer(int number, const Picture& picture) {
    const auto portrait = cropped(flattened(picture), 1, 0.3);
    Entries all;
    for (const auto& place : engineer_places(number)) put(place, portrait, colours_of(place), all);
    large_.set(owned_by("ingegnere", number), std::move(all));
}
void Graphics::restore_driver(int number) {
    restore(driver_places(number));
    large_.remove(owned_by("pilota", number));
}
void Graphics::restore_engineer(int number) {
    restore(engineer_places(number));
    large_.remove(owned_by("ingegnere", number));
}

// Logos have different shapes, at most this large.
namespace {
constexpr int logo_width = 86, logo_height = 62, narrowest_logo = 46;
}
Picture Graphics::logo(int team) const {
    const auto place = logo_places(team)[0];
    const auto& i = image(place.image);
    if (auto own = large_.find(owned_by("squadra", team), &user_[i.frames[0]], i.width, i.height)) return *own;
    const auto whole = show(framed_logo_places(team)[0]);
    Picture out(logo_width, logo_height);
    const int left = (whole.width - logo_width) / 2, top = (whole.height - logo_height) / 2;
    for (int y = 0; y < logo_height; ++y) std::copy_n(whole.at(left, top + y), logo_width * 4, out.at(0, y));
    return out;
}

// What is around the logos: at each place the number that most teams have.
std::vector<std::uint8_t> Graphics::frame_around_logo(std::size_t which) const {
    std::vector<const std::uint8_t*> all;
    std::size_t size = 0;
    for (int team = 0; team < teams; ++team) {
        const auto place = framed_logo_places(team)[which];
        const auto& i = image(place.image);
        size = static_cast<std::size_t>(i.width) * static_cast<std::size_t>(i.height);
        all.push_back(&user_original_[i.frames[static_cast<std::size_t>(place.frame)]]);
    }
    std::vector<std::uint8_t> out(size);
    for (std::size_t k = 0; k < size; ++k) {
        std::array<int, 256> uses{};
        for (const auto* numbers : all) ++uses[numbers[k]];
        out[k] = static_cast<std::uint8_t>(std::max_element(uses.begin(), uses.end()) - uses.begin());
    }
    return out;
}

void Graphics::set_logo(int team, const Picture& picture) {
    const auto logo = padded(flattened(trimmed(picture)), static_cast<double>(narrowest_logo) / logo_height, static_cast<double>(logo_width) / logo_height);
    Entries all;
    for (const auto& place : logo_places(team)) put(place, logo, colours_of(place), all);
    double w, h;
    fit(logo, logo_width, logo_height, w, h);
    const int width = static_cast<int>(std::lround(w)), height = static_cast<int>(std::lround(h));
    const auto framed = framed_logo_places(team);
    for (std::size_t which = 0; which < framed.size(); ++which) {
        const auto& place = framed[which];
        auto usable = colours_of(place);
        if (which == 0) { // two images share the teams
            const auto more = colours_of({place.image == 478 ? 479 : 478, 0, place.palette});
            for (std::size_t i = 0; i < 256; ++i) usable[i] |= more[i];
        }
        const auto numbers = to_palette(resized(logo, width, height), *place.palette, usable);
        auto whole = frame_around_logo(which);
        const auto& i = image(place.image);
        const int left = (i.width - width) / 2, top = (i.height - height) / 2;
        for (int y = 0; y < height; ++y) std::copy_n(&numbers[static_cast<std::size_t>(y * width)], width, &whole[static_cast<std::size_t>((top + y) * i.width + left)]);
        auto around = resized(with_colours(whole.data(), i.width, i.height, *place.palette), i.width * large, i.height * large);
        lay(around, resized(logo, width * large, height * large), left * large, top * large);
        all.push_back(LargePictures::entry(whole.data(), i.width, i.height, *place.palette, std::move(around)));
        put(place, whole);
    }
    large_.set(owned_by("squadra", team), std::move(all));
}
void Graphics::restore_logo(int team) {
    large_.remove(owned_by("squadra", team));
    restore(logo_places(team));
    restore(framed_logo_places(team));
}

// The engines: a large picture of each, three smaller ones, and two of the
// logo, one of which has a hole where the logo is not.
Graphics::MainPlace Graphics::main_place(std::uint32_t at, int frame, const Palette& palette) const {
    const auto h = header(main_, at);
    if (static_cast<std::uint32_t>(frame) >= h.frames) unknown();
    std::uint64_t start = at + std::uint64_t{16};
    for (; frame; --frame) start += 4 + word(main_, start);
    const auto size = word(main_, start);
    if (start + 4 + size > main_.size() || (h.kind == 1 && size != h.width * h.height)) unknown();
    return {static_cast<std::uint32_t>(start + 4), size, static_cast<int>(h.width), static_cast<int>(h.height), &palette, h.kind == 0};
}
Graphics::MainPlaces Graphics::engine_places(int n) const {
    const auto& at = layout(files_);
    return {main_place(at.first_engine + static_cast<std::uint32_t>(n) * engine_size, 0, office_), main_place(at.engine_sheets[0], n, talk_),
            main_place(at.engine_sheets[1], n, start_), main_place(at.engine_sheets[2], n, office_)};
}
Graphics::MainPlaces Graphics::engine_logo_places(int n) const {
    const auto& at = layout(files_);
    return {main_place(at.logo_sheets[0], n, start_), main_place(at.logo_sheets[1], n, start_)};
}
std::vector<std::uint8_t> Graphics::numbers_at(const MainPlace& place) const {
    const auto* from = &main_[place.start];
    if (!place.packed) return {from, from + place.size};
    std::vector<std::uint8_t> numbers(static_cast<std::size_t>(place.width) * static_cast<std::size_t>(place.height));
    std::size_t to = 0;
    for (std::uint32_t at = 0; at < place.size && to < numbers.size();) {
        if (from[at]) numbers[to++] = from[at++];
        else if (at + 1 < place.size) to += from[at + 1], at += 2;
        else break;
    }
    return numbers;
}
void Graphics::restore(const MainPlaces& places) {
    for (const auto& place : places) {
        const auto old = files_.original(main_name, place.start, place.size);
        std::copy(old.begin(), old.end(), main_.begin() + place.start);
    }
    main_changed_ = true;
}

Picture Graphics::engine(int number) const {
    const auto place = engine_places(number)[0];
    const auto* numbers = &main_[place.start];
    if (auto own = large_.find(owned_by("motore", number), numbers, place.width, place.height)) return *own;
    return with_colours(numbers, place.width, place.height, *place.palette);
}
void Graphics::set_engine(int number, const Picture& picture) {
    const auto whole = flattened(picture);
    const auto places = engine_places(number);
    std::vector<MainPlaces> others;
    for (int n = 0; n < engines; ++n) others.push_back(engine_places(n));
    Entries all;
    for (std::size_t which = 0; which < places.size(); ++which) {
        const auto& place = places[which];
        Colours usable{};
        for (const auto& other : others)
            for (const auto value : files_.original(main_name, other[which].start, other[which].size)) usable[value] = true;
        if (place.packed) {
            usable[0] = false;
            if (place.size != static_cast<std::uint32_t>(place.width * place.height)) unknown(); // none has holes
        }
        const auto part = cropped(whole, static_cast<double>(place.width) / place.height);
        const auto numbers = to_palette(resized(part, place.width, place.height), *place.palette, usable);
        std::copy(numbers.begin(), numbers.end(), main_.begin() + place.start);
        all.push_back(LargePictures::entry(numbers.data(), place.width, place.height, *place.palette, resized(part, place.width * large, place.height * large)));
    }
    large_.set(owned_by("motore", number), std::move(all));
    main_changed_ = true;
}
void Graphics::restore_engine(int number) {
    restore(engine_places(number));
    large_.remove(owned_by("motore", number));
}

int Graphics::logo_of_engine(int engine) { return engine_logo_of[engine]; }
Picture Graphics::engine_logo(int logo) const {
    const auto place = engine_logo_places(logo)[1];
    const auto numbers = numbers_at(place);
    if (auto own = large_.find(owned_by("logo-motore", logo), numbers.data(), place.width, place.height)) return trimmed(*own);
    return trimmed(with_colours(numbers.data(), place.width, place.height, *place.palette, true));
}
void Graphics::set_engine_logo(int number, const Picture& picture) {
    const auto logo = flattened(trimmed(picture));
    const auto places = engine_logo_places(number);
    Colours usable{};
    for (int n = 0; n < engine_logos; ++n)
        for (const auto value : numbers_at(engine_logo_places(n)[0])) usable[value] = true;
    usable[0] = false;
    Entries all;

    // In the middle of a plain area.
    const auto& plain = places[0];
    const auto background = files_.original(main_name, plain.start, 1)[0];
    std::vector<std::uint8_t> numbers(plain.size, background);
    double w, h;
    fit(logo, plain.width - 8, plain.height, w, h);
    int width = std::max(1, static_cast<int>(std::lround(w))), height = std::max(1, static_cast<int>(std::lround(h)));
    const auto place_logo = [&](std::vector<std::uint8_t>& to, int across, int left, int top) {
        const auto small = to_palette(resized(logo, width, height), start_, usable);
        for (int y = 0; y < height; ++y) std::copy_n(&small[static_cast<std::size_t>(y * width)], width, &to[static_cast<std::size_t>((top + y) * across + left)]);
    };
    int left = (plain.width - width) / 2, top = (plain.height - height) / 2;
    place_logo(numbers, plain.width, left, top);
    std::copy(numbers.begin(), numbers.end(), main_.begin() + plain.start);
    Picture whole(plain.width * large, plain.height * large);
    for (std::size_t k = 0; k < whole.pixels.size(); ++k) whole.pixels[k] = k % 4 == 3 ? 255 : start_[background][k % 4];
    lay(whole, resized(logo, width * large, height * large), left * large, top * large);
    all.push_back(LargePictures::entry(numbers.data(), plain.width, plain.height, start_, std::move(whole)));

    // At the top right in front of the engine. There is only as much room in
    // the file as the old logo needed, so the game's image may be smaller than
    // the large one, which covers all of it.
    const auto& corner = places[1];
    double most_w, most_h;
    fit(logo, corner.width, corner.height, most_w, most_h);
    const auto large_width = std::max(1, static_cast<int>(most_w * large)), large_height = std::max(1, static_cast<int>(most_h * large));
    Bytes packed;
    for (double part = 1; part > 0.1; part -= 0.02) {
        width = std::max(1, static_cast<int>(most_w * part)), height = std::max(1, static_cast<int>(most_h * part));
        numbers.assign(static_cast<std::size_t>(corner.width) * static_cast<std::size_t>(corner.height), 0);
        place_logo(numbers, corner.width, corner.width - width, 0);
        packed.clear();
        for (int y = 0; y < corner.height; ++y) {
            const int empty = y < height ? corner.width - width : corner.width;
            if (empty) packed.push_back(0), packed.push_back(static_cast<std::uint8_t>(empty));
            const auto* row = &numbers[static_cast<std::size_t>(y * corner.width)];
            packed.insert(packed.end(), row + empty, row + corner.width);
        }
        if (packed.size() <= corner.size) break;
    }
    if (packed.size() > corner.size) unknown();
    packed.resize(corner.size);
    std::copy(packed.begin(), packed.end(), main_.begin() + corner.start);
    Picture over(corner.width * large, corner.height * large);
    lay(over, resized(logo, large_width, large_height), over.width - large_width, 0);
    all.push_back(LargePictures::entry(numbers.data(), corner.width, corner.height, start_, std::move(over)));
    large_.set(owned_by("logo-motore", number), std::move(all));
    main_changed_ = true;
}
void Graphics::restore_engine_logo(int logo) {
    restore(engine_logo_places(logo));
    large_.remove(owned_by("logo-motore", logo));
}

Picture Graphics::sponsor(int number, const Offsets& offsets) const {
    Header h;
    const auto found = unpack(main_, offsets.at(2), h);
    std::vector<std::uint8_t> numbers;
    for (const int value : found) numbers.push_back(static_cast<std::uint8_t>(std::max(value, 0)));
    const int width = static_cast<int>(h.width), height = static_cast<int>(h.height);
    if (auto own = large_.find(sponsor_owner(number), numbers.data(), width, height)) return *own;
    return with_colours(numbers.data(), width, height, office_);
}
Picture Graphics::sticker(const Offsets& offsets, int number) const {
    Header h;
    const auto numbers = unpack(main_, offsets.at(static_cast<std::size_t>(flat_sponsors + number)), h);
    Picture out(static_cast<int>(h.width), static_cast<int>(h.height));
    for (std::size_t k = 0; k < numbers.size(); ++k) {
        if (numbers[k] < 0) continue;
        const auto& colour = car_[static_cast<std::size_t>(numbers[k])];
        std::copy(colour.begin(), colour.end(), &out.pixels[k * 4]);
        out.pixels[k * 4 + 3] = 255;
    }
    return out;
}

Picture Graphics::wide_sponsor(int number, const Offsets& offsets) const {
    constexpr std::size_t straight = 44; // on the helmet, almost from the front
    Header h;
    std::vector<std::uint8_t> numbers;
    for (const int value : unpack(main_, offsets.at(straight), h)) numbers.push_back(static_cast<std::uint8_t>(std::max(value, 0)));
    for (const auto& owner : {wide_sponsor_owner(number), sponsor_owner(number)})
        if (auto own = large_.find(owner, numbers.data(), static_cast<int>(h.width), static_cast<int>(h.height))) return trimmed(*own);
    return trimmed(sticker(offsets, static_cast<int>(straight) - flat_sponsors));
}

void Graphics::set_sponsor(int number, Offsets& offsets, const Picture& picture) {
    Entries large_ones;
    const auto logo = trimmed(without_background(picture));
    // From the front, on what is behind most of the logos.
    const Palette* palettes[flat_sponsors] = {&office_, &talk_, &office_, &start_};
    for (std::size_t kind = 0; kind < flat_sponsors; ++kind) {
        std::vector<std::vector<int>> all;
        Colours usable{};
        for (std::size_t i = kind; i < all_sponsors_.size(); i += sponsor_offsets) {
            Header h;
            all.push_back(unpack(main_, all_sponsors_[i], h));
            if (h.width != flat_size || h.height != flat_size) unknown();
            for (const int number : all.back())
                if (number > 0) usable[static_cast<std::size_t>(number)] = true;
        }
        Picture front(flat_size, flat_size);
        for (std::size_t k = 0; k < flat_size * flat_size; ++k) {
            for (std::size_t c = 0; c < 3; ++c) {
                std::vector<std::uint8_t> values;
                for (const auto& numbers : all) values.push_back((*palettes[kind])[static_cast<std::size_t>(std::max(numbers[k], 0))][c]);
                // Most of the logos are dark on something light.
                std::nth_element(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(values.size() * 7 / 10), values.end());
                front.pixels[k * 4 + c] = values[values.size() * 7 / 10];
            }
            front.pixels[k * 4 + 3] = 255;
        }
        double w, h;
        fit(logo, flat_size - 6, flat_size - 6, w, h);
        const int width = std::max(1, static_cast<int>(std::lround(w))), height = std::max(1, static_cast<int>(std::lround(h)));
        auto larger = resized(front, flat_size * large, flat_size * large);
        const int left = (flat_size - width) / 2, top = (flat_size - height) / 2;
        lay(front, resized(logo, width, height), left, top);
        lay(larger, resized(logo, width * large, height * large), left * large, top * large);
        const auto numbers = to_palette(front, *palettes[kind], usable);
        large_ones.push_back(LargePictures::entry(numbers.data(), flat_size, flat_size, *palettes[kind], std::move(larger)));
        const auto at = static_cast<std::uint32_t>(main_.size());
        for (const int value : {1, flat_size, flat_size, 1, flat_size * flat_size}) add_word(main_, static_cast<std::uint32_t>(value));
        main_.insert(main_.end(), numbers.begin(), numbers.end());
        offsets.at(kind) = at;
    }
    // A wide one that the player has chosen stays.
    add_stickers(offsets, logo, true, !large_.has(wide_sponsor_owner(number)), large_ones);
    large_.set(sponsor_owner(number), std::move(large_ones));
}
void Graphics::set_wide_sponsor(int number, Offsets& offsets, const Picture& picture) {
    Entries large_ones;
    add_stickers(offsets, trimmed(without_background(picture)), false, true, large_ones);
    large_.set(wide_sponsor_owner(number), std::move(large_ones));
}

void Graphics::add_stickers(Offsets& offsets, const Picture& logo, bool square_ones, bool wide_ones, Entries& large_ones) {
    // Large enough for all of them, and no larger, so that few samples do.
    double w, h;
    const auto source_for = [&](double most) {
        fit(logo, most, most, w, h);
        return resized(logo, std::max(1, static_cast<int>(w)), std::max(1, static_cast<int>(h)));
    };
    const auto source = source_for(160), large_source = source_for(160 * large);
    for (std::size_t i = 0; i < std::size(stickers); ++i) {
        if (!(is_wide_place(i) ? wide_ones : square_ones)) continue;
        const auto& s = stickers[i];
        const auto size = header(main_, all_sponsors_[flat_sponsors + i]);
        const int width = static_cast<int>(size.width), height = static_cast<int>(size.height);
        const Perspective to_logo(s.corners);
        const auto spot = spot_for(Seen(s.corners), sticker_rooms_[i], width, height, static_cast<double>(logo.width) / logo.height);
        const auto seen = [&](const Picture& from_picture, int scale, int samples) {
            Picture sticker(width * scale, height * scale);
            for (int y = 0; y < sticker.height; ++y) {
                for (int x = 0; x < sticker.width; ++x) {
                    int sum[4] = {};
                    for (int k = 0; k < samples * samples; ++k) {
                        double u, v;
                        to_logo((x + (k % samples + 0.5) / samples) / scale, (y + (k / samples + 0.5) / samples) / scale, u, v);
                        u = (u - spot.left) / spot.width, v = (v - spot.top) / spot.height;
                        if (!(u >= 0 && u < 1 && v >= 0 && v < 1)) continue;
                        const auto* from = from_picture.at(static_cast<int>(u * from_picture.width), static_cast<int>(v * from_picture.height));
                        for (int c = 0; c < 3; ++c) sum[c] += from[c] * from[3];
                        sum[3] += from[3];
                    }
                    auto* to = sticker.at(x, y);
                    if (sum[3]) for (int c = 0; c < 3; ++c) to[c] = static_cast<std::uint8_t>(sum[c] / sum[3]);
                    to[3] = static_cast<std::uint8_t>(sum[3] / (samples * samples));
                }
            }
            return sticker;
        };
        const auto sticker = seen(source, 1, 5);
        const auto colours = to_palette(sticker, car_, sticker_colours_, s.light / 100.0);
        std::vector<int> numbers(colours.begin(), colours.end());
        for (std::size_t k = 0; k < numbers.size(); ++k)
            if (sticker.pixels[k * 4 + 3] < 128) numbers[k] = -1;
        Bytes drawn;
        for (const int value : numbers) drawn.push_back(static_cast<std::uint8_t>(std::max(value, 0)));
        large_ones.push_back(LargePictures::entry(drawn.data(), width, height, car_, darker(seen(large_source, large, 3), s.light / 100.0)));
        offsets.at(flat_sponsors + i) = static_cast<std::uint32_t>(main_.size());
        add_packed(main_, numbers, width, height);
    }
    main_changed_ = true;
}

std::uint32_t Graphics::team_colour_offset(const GameFiles& files, int number) { return layout(files).first_team_colour + static_cast<std::uint32_t>(number - 1) * team_colour_size; }
std::array<std::uint8_t, 3> Graphics::team_colour(int number) const {
    constexpr std::size_t middle = 215; // of 193 to 250, from light to dark
    return palette_at(main_, team_colour_offset(files_, number) + 4, 63)[middle];
}

void Graphics::save() {
    if (user_changed_) files_.write(user_name, user_);
    if (main_changed_) files_.write(main_name, main_);
    large_.save();
    user_changed_ = main_changed_ = false;
}
}
