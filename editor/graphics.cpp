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
constexpr int engine_width = 298, engine_height = 194;
constexpr std::uint32_t engine_size = 20 + engine_width * engine_height;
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
    {{{142, 94}, {182, 40}, {176, 283}, {137, 302}}, 46}, {{{5, 47}, {423, 43}, {420, 182}, {-5, 175}}, 62},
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
}

// The English pictures have other texts and so other sizes, but the same order.
const Graphics::Layout& Graphics::layout(const GameFiles& files) {
    static constexpr Layout italian{35262287, 0xeefb5c, 10363058, 0x52e218, 0x43b9be, 0x12b41d4, 0xe99344, 0x706ecf, 0xabfa19, 0x142e72c, 0x1032229};
    static constexpr Layout english{35094831, 0xed292e, 10260143, 0x529735, 0x4376b8, 0x12926bd, 0xe7c621, 0x6ffa28, 0xaa4ea5, 0x140c3e7, 0x1014d3a};
    return files.english() ? english : italian;
}

Graphics::Graphics(GameFiles& files) : files_(files), user_(files.read(user_name)), user_original_(files.original(user_name)), main_(files.read(main_name)) {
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
        for (const int number : unpack(main_, all_sponsors_[i], h))
            if (number > 0) sticker_colours_[static_cast<std::size_t>(number)] = true;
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
    Picture out(i.width, i.height);
    const auto* from = &user_[i.frames[static_cast<std::size_t>(place.frame)]];
    for (std::size_t k = 0; k < out.pixels.size(); ++k) out.pixels[k] = k % 4 == 3 ? 255 : (*place.palette)[from[k / 4]][k % 4];
    return out;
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
void Graphics::put(const Place& place, const Picture& picture, const Colours& usable) {
    const auto& i = image(place.image);
    put(place, to_palette(resized(picture, i.width, i.height), *place.palette, usable, place.light));
}
void Graphics::restore(const Places& places) {
    for (const auto& place : places) {
        const auto& i = image(place.image);
        const auto start = i.frames[static_cast<std::size_t>(place.frame)];
        std::copy_n(user_original_.begin() + start, i.width * i.height, user_.begin() + start);
    }
    user_changed_ = true;
}

Picture Graphics::driver(int number) const { return show(driver_places(number)[0]); }
Picture Graphics::engineer(int number) const { return show(engineer_places(number)[0]); }
void Graphics::set_driver(int number, const Picture& picture) {
    const auto portrait = cropped(flattened(picture), 1, 0.3); // a face is in the upper half
    for (const auto& place : driver_places(number)) put(place, portrait, colours_of(place));
}
void Graphics::set_engineer(int number, const Picture& picture) {
    const auto portrait = cropped(flattened(picture), 1, 0.3);
    for (const auto& place : engineer_places(number)) put(place, portrait, colours_of(place));
}
void Graphics::restore_driver(int number) { restore(driver_places(number)); }
void Graphics::restore_engineer(int number) { restore(engineer_places(number)); }

// Logos have different shapes, at most this large.
namespace {
constexpr int logo_width = 86, logo_height = 62, narrowest_logo = 46;
}
Picture Graphics::logo(int team) const {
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
    for (const auto& place : logo_places(team)) put(place, logo, colours_of(place));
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
        put(place, whole);
    }
}
void Graphics::restore_logo(int team) {
    restore(logo_places(team));
    restore(framed_logo_places(team));
}

std::uint32_t Graphics::engine_pixels(int number) const {
    const auto at = layout(files_).first_engine + static_cast<std::uint32_t>(number) * engine_size;
    const auto h = header(main_, at);
    if (h.kind != 1 || h.width != engine_width || h.height != engine_height) unknown();
    return at + 20;
}
Picture Graphics::engine(int number) const {
    const auto start = engine_pixels(number);
    Picture out(engine_width, engine_height);
    for (std::size_t k = 0; k < out.pixels.size(); ++k) out.pixels[k] = k % 4 == 3 ? 255 : office_[main_[start + k / 4]][k % 4];
    return out;
}
void Graphics::set_engine(int number, const Picture& picture) {
    Colours usable{};
    for (int n = 0; n < engines; ++n)
        for (const auto value : files_.original(main_name, engine_pixels(n), engine_width * engine_height)) usable[value] = true;
    const auto numbers = to_palette(resized(cropped(flattened(picture), static_cast<double>(engine_width) / engine_height), engine_width, engine_height), office_, usable);
    std::copy(numbers.begin(), numbers.end(), main_.begin() + engine_pixels(number));
    main_changed_ = true;
}
void Graphics::restore_engine(int number) {
    const auto start = engine_pixels(number);
    const auto old = files_.original(main_name, start, engine_width * engine_height);
    std::copy(old.begin(), old.end(), main_.begin() + start);
    main_changed_ = true;
}

Picture Graphics::sponsor(const Offsets& offsets) const {
    Header h;
    const auto numbers = unpack(main_, offsets.at(2), h);
    Picture out(static_cast<int>(h.width), static_cast<int>(h.height));
    for (std::size_t k = 0; k < numbers.size(); ++k)
        for (std::size_t c = 0; c < 4; ++c) out.pixels[k * 4 + c] = c == 3 ? 255 : numbers[k] < 0 ? 0 : office_[static_cast<std::size_t>(numbers[k])][c];
    return out;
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

void Graphics::set_sponsor(Offsets& offsets, const Picture& picture) {
    const auto logo = trimmed(picture);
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
        const auto small = resized(logo, width, height);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const auto* from = small.at(x, y);
                auto* to = front.at((flat_size - width) / 2 + x, (flat_size - height) / 2 + y);
                for (int c = 0; c < 3; ++c) to[c] = static_cast<std::uint8_t>((from[c] * from[3] + to[c] * (255 - from[3])) / 255);
            }
        }
        const auto numbers = to_palette(front, *palettes[kind], usable);
        const auto at = static_cast<std::uint32_t>(main_.size());
        for (const int value : {1, flat_size, flat_size, 1, flat_size * flat_size}) add_word(main_, static_cast<std::uint32_t>(value));
        main_.insert(main_.end(), numbers.begin(), numbers.end());
        offsets.at(kind) = at;
    }

    // Large enough for all of them, and no larger, so that few samples do.
    double w, h;
    fit(logo, 160, 160, w, h);
    const auto source = resized(logo, std::max(1, static_cast<int>(w)), std::max(1, static_cast<int>(h)));
    for (std::size_t i = 0; i < std::size(stickers); ++i) {
        const auto& s = stickers[i];
        const auto size = header(main_, all_sponsors_[flat_sponsors + i]);
        const int width = static_cast<int>(size.width), height = static_cast<int>(size.height);
        const Perspective to_logo(s.corners);
        const auto length = [&](int a, int b) { return std::hypot(s.corners[a][0] - s.corners[b][0], s.corners[a][1] - s.corners[b][1]); };
        const double across = length(0, 1) + length(3, 2), down = length(1, 2) + length(0, 3);
        fit(source, across, down, w, h);
        const double part_x = w / across, part_y = h / down;
        constexpr int samples = 5;
        Picture sticker(width, height);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                int sum[4] = {};
                for (int k = 0; k < samples * samples; ++k) {
                    double u, v;
                    to_logo(x + (k % samples + 0.5) / samples, y + (k / samples + 0.5) / samples, u, v);
                    u = (u - 0.5) / part_x + 0.5, v = (v - 0.5) / part_y + 0.5;
                    if (u < 0 || u >= 1 || v < 0 || v >= 1) continue;
                    const auto* from = source.at(static_cast<int>(u * source.width), static_cast<int>(v * source.height));
                    for (int c = 0; c < 3; ++c) sum[c] += from[c] * from[3];
                    sum[3] += from[3];
                }
                auto* to = sticker.at(x, y);
                if (sum[3]) for (int c = 0; c < 3; ++c) to[c] = static_cast<std::uint8_t>(sum[c] / sum[3]);
                to[3] = static_cast<std::uint8_t>(sum[3] / (samples * samples));
            }
        }
        const auto colours = to_palette(sticker, car_, sticker_colours_, s.light / 100.0);
        std::vector<int> numbers(colours.begin(), colours.end());
        for (std::size_t k = 0; k < numbers.size(); ++k)
            if (sticker.pixels[k * 4 + 3] < 128) numbers[k] = -1;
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
    user_changed_ = main_changed_ = false;
}
}
