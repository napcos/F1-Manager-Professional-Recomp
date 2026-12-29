#include "track.hpp"

#include "canvas.hpp"
#include "input.hpp"
#include "recomp/language.hpp"
#include "scene.hpp"
#include "variables.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <deque>
#include <string>
#include <vector>

using recomp::tr;
using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;
namespace {
constexpr int game_width = Scenery::game_width, game_height = Scenery::game_height;

track::Size size = track::Size::wide, before_full = track::Size::wide;
Gpu::Track view;     // the last one there was
Gpu::Layout layout;  // of the window
bool there = false;  // the view
bool filling = false;
Clock::time_point last_seen, last_clear, last_moved;
int mouse_x = 0, mouse_y = 0; // in the window
int pointer_right = 0, pointer_down = 0;

// The game's variables in Italian F1.EXE.
constexpr std::uint32_t automatic_camera = 0x27bda4; // the television director chooses
constexpr std::uint32_t camera = 0x18c484;           // 0 from above, 1 the driver's, -1 behind him, from 2 beside the track
constexpr std::uint32_t car_shown = 0x27fd5c, car_shown_since = 0x27fd60;
constexpr std::uint32_t ranking = 0x1f6dbc;          // numbers of cars, the first one leads; -1 at the end
constexpr std::uint32_t ranking_at = 0x27bda8;       // where the car shown is in it
constexpr std::uint32_t car_count = 0x271af0;
constexpr std::uint32_t session = 0x18d798; // practices, qualifying, and the race
constexpr int race = 6;
constexpr std::uint32_t cars = 0x211400, car_size = 0x740, car_number = 0x08, car_driver = 0x470;
constexpr std::uint32_t drivers = 0x224d4c, driver_size = 0x238, driver_surname = 0x28;
constexpr int most_cars = 24, most_drivers = 60;

int car_value(int car, std::uint32_t field) { return variables::get(cars + static_cast<std::uint32_t>(car) * car_size + field); }

std::vector<int> ranked() {
    std::vector<int> all;
    for (std::uint32_t i = 0; i < most_cars; ++i) {
        const int car = variables::get(ranking + 4 * i);
        if (car < 0 || car >= most_cars) break;
        all.push_back(car);
    }
    return all;
}

std::string name_of(int car) {
    const int driver = car_value(car, car_driver);
    if (driver < 1 || driver >= most_drivers) return "";
    const auto* text = variables::place(drivers + static_cast<std::uint32_t>(driver) * driver_size + driver_surname);
    std::string name;
    for (std::size_t i = 0; i < 16 && text[i]; ++i) name += text[i] >= 0x20 && text[i] < 0x7f ? static_cast<char>(text[i]) : ' ';
    return name;
}

// As the game does it when somebody clicks on a row of its ranking.
void follow(int step) {
    auto all = ranked();
    const bool any_ranking = !all.empty();
    if (!any_ranking) // before the end of the first lap
        for (int i = 0; i < std::min(variables::get(car_count), most_cars); ++i) all.push_back(i);
    if (all.empty()) return;
    const auto now = std::find(all.begin(), all.end(), variables::get(car_shown));
    const int count = static_cast<int>(all.size());
    const int at = now == all.end() ? 0 : (static_cast<int>(now - all.begin()) + step + count) % count;
    const int car = all[static_cast<std::size_t>(at)];
    if (any_ranking) variables::set(ranking_at, at);
    variables::set(car_shown, car);
    variables::set(car_shown_since, 0);
}

// Presses of the game's own buttons, which it shows left of its view. It looks at the mouse
// once for each picture, so it needs some of them for each part.
struct Step {
    enum { move, down, up } what;
    int x, y;
    milliseconds after;
};
std::deque<Step> steps;
Clock::time_point last_step;
unsigned last_picture = 0;
constexpr int nowhere_x = 320, nowhere_y = 326; // a place without buttons

void press_game(int x, int y) {
    if (steps.size() > 8) return;
    steps.push_back({Step::move, x, y, milliseconds(0)});
    steps.push_back({Step::down, x, y, milliseconds(60)});
    steps.push_back({Step::up, x, y, milliseconds(90)});
    steps.push_back({Step::move, nowhere_x, nowhere_y, milliseconds(60)});
}
void run_steps() {
    const auto now = Clock::now();
    const auto noticed = [&] { return scene::drawn() - last_picture >= 2 || now - last_step > milliseconds(700); };
    while (!steps.empty() && now - last_step >= steps.front().after && (steps.front().after.count() == 0 || noticed())) {
        const auto step = steps.front();
        steps.pop_front();
        last_step = now, last_picture = scene::drawn();
        if (step.what == Step::move) input::move_mouse(step.x, step.y, game_width, game_height);
        else input::press_button(0, step.what == Step::down);
    }
}

// The bar, or the button that is there without it.
struct Item {
    Box box;
    std::string label;
    bool lit;
    void (*choose)();
};
std::vector<Item> items; // boxes in units of the bar
int hovered = -1;
float scale = 1;                                 // pixels for each unit
int bar_left = 0, bar_top = 0, bar_width = 0, bar_height = 0; // see Gpu::show_bar
std::string drawn;                               // what the bar shows, to draw it only when that changes

constexpr std::uint32_t orange = 0xffa81e, white = 0xffffff, lilac = 0xcfc4ff;
constexpr float bar_units = 46, text_size = 14.5f;

void leave() { track::choose(before_full); }
void enter() { track::choose(track::Size::full); }

// Pixels with rounded corners, and see-through.
std::vector<std::uint32_t> cut(const Canvas& canvas, float radius, float opacity) {
    std::vector<std::uint32_t> pixels(canvas.pixels(), canvas.pixels() + static_cast<std::size_t>(canvas.width() * canvas.height()));
    const float w = static_cast<float>(canvas.width()), h = static_cast<float>(canvas.height()), r = radius * scale;
    for (int y = 0; y < canvas.height(); ++y)
        for (int x = 0; x < canvas.width(); ++x) {
            const float dx = std::max(std::fabs(static_cast<float>(x) + 0.5f - w / 2) - w / 2 + r, 0.0f), dy = std::max(std::fabs(static_cast<float>(y) + 0.5f - h / 2) - h / 2 + r, 0.0f);
            const float cover = std::clamp(r + 0.5f - std::hypot(dx, dy), 0.0f, 1.0f) * opacity;
            auto& pixel = pixels[static_cast<std::size_t>(y * canvas.width() + x)];
            pixel = (pixel & 0xffffff) | static_cast<std::uint32_t>(std::lround(cover * 255)) << 24;
        }
    return pixels;
}

void draw_bar(Gpu& gpu) {
    const int now = variables::get(camera), car = std::clamp(variables::get(car_shown), 0, most_cars - 1);
    const bool automatic = variables::get(automatic_camera) != 0;
    const auto all = ranked();
    const auto place = std::find(all.begin(), all.end(), car);
    // In other sessions the game also ranks cars that have no time yet.
    const std::string number = std::to_string(car_value(car, car_number)), driver = name_of(car),
                      rank = place == all.end() || variables::get(session) != race ? "" : std::to_string(place - all.begin() + 1) + tr("°", ".");

    items.clear();
    float x = 7;
    const auto add = [&](const std::string& label, bool lit, void (*choose)(), float width = 0) {
        if (width == 0) width = Canvas::text_width(label, text_size) + 26;
        items.push_back({{x, 7, width, bar_units - 14}, label, lit, choose});
        x += width + 5;
    };
    add(tr("TV", "TV"), automatic, [] { press_game(30, 237); });
    add(tr("Dall'alto", "Overhead"), !automatic && now == 0, [] { press_game(30, 278); });
    // Nothing may move when the camera changes, or a second click would meet something else.
    const char *ahead = tr("Pilota", "Driver"), *behind = tr("Pilota, dietro", "Driver, rear");
    add(now == -1 && !automatic ? behind : ahead, !automatic && (now == 1 || now == -1), [] { press_game(30, 322); }, Canvas::text_width(behind, text_size) + 22);
    const bool beside = !automatic && now >= 2;
    const std::string trackside = tr("Pista", "Trackside");
    add("‹", false, [] { press_game(20, 392); }, 28);
    add(beside ? trackside + " " + std::to_string(now - 1) : trackside, beside, [] { press_game(30, 365); }, Canvas::text_width(trackside + " 00", text_size) + 22);
    add("›", false, [] { press_game(38, 392); }, 28);
    x += 9;
    const float first_line = x;
    x += 9;
    add("‹", false, [] { follow(-1); }, 28);
    const float car_at = x, number_width = 34;
    x += number_width + 178;
    add("›", false, [] { follow(1); }, 28);
    x += 9;
    const float second_line = x;
    x += 9;
    add(tr("Schermata normale", "Normal view"), false, leave);
    const float width = x + 2;

    scale = std::min(static_cast<float>(layout.window_height) / 720, static_cast<float>(layout.window_width) * 0.96f / width);
    bar_width = std::max(static_cast<int>(width * scale), 1), bar_height = std::max(static_cast<int>(bar_units * scale), 1);
    bar_left = (layout.window_width - bar_width) / 2, bar_top = layout.window_height - bar_height - static_cast<int>(16 * scale);

    std::string state = std::to_string(bar_width) + " " + std::to_string(layout.window_height) + number + driver + rank + std::to_string(hovered);
    for (const auto& item : items) state += item.label + (item.lit ? "+" : "-");
    if (state == drawn) return;
    drawn = state;
    Canvas canvas(bar_width, bar_height, scale);
    canvas.fill({0, 0, width, bar_units}, 0x1a1236, 0x0b0819);
    for (const float line : {first_line, second_line}) canvas.fill({line - 1, 11, 1.5f, bar_units - 22}, 0x5a4a9c, 0x5a4a9c);
    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto& item = items[i];
        const bool hover = static_cast<int>(i) == hovered;
        canvas.fill(item.box, item.lit ? orange : hover ? 0x7a4be0 : 0x43289a, item.lit ? 0xe08a00 : hover ? 0x5a2bb8 : 0x2f1a72, 9);
        const float text = Canvas::text_width(item.label, text_size);
        canvas.text(item.label, item.box.x + (item.box.w - text) / 2, bar_units / 2, text_size, item.lit ? 0x1a1236 : hover ? white : lilac);
    }
    canvas.fill({car_at, 9, number_width, bar_units - 18}, 0xfff200, 0xffe600, 4);
    canvas.text(number, car_at + (number_width - Canvas::text_width(number, 17)) / 2, bar_units / 2, 17, 0x101010);
    canvas.text(driver, car_at + number_width + 10, bar_units / 2, text_size, white);
    const float rank_width = Canvas::text_width(rank, text_size);
    canvas.text(rank, car_at + number_width + 170 - rank_width, bar_units / 2, text_size, orange);
    const auto pixels = cut(canvas, 13, 0.88f);
    gpu.show_bar(pixels.data(), bar_left, bar_top, bar_width, bar_height);
}

// Beside the view, in the style of the game's own ones on the other side.
void draw_button(Gpu& gpu) {
    constexpr float units = 25; // of the game
    constexpr float button_x = 600.5f, button_y = 112;
    scale = static_cast<float>(layout.width) / game_width;
    bar_width = bar_height = std::max(static_cast<int>(units * scale), 1);
    bar_left = layout.wing + static_cast<int>(button_x * scale), bar_top = static_cast<int>(button_y * static_cast<float>(layout.height) / game_height);
    items = {{{0, 0, units, units}, "", false, enter}};
    const std::string state = "button " + std::to_string(bar_width) + " " + std::to_string(bar_left) + " " + std::to_string(bar_top) + " " + std::to_string(hovered);
    if (state == drawn) return;
    drawn = state;
    Canvas canvas(bar_width, bar_height, scale);
    canvas.fill({0, 0, units, units}, 0xb9bcc4, 0x4a4d57);
    canvas.fill({1.2f, 1.2f, units - 2.4f, units - 2.4f}, 0x15161c, 0x15161c);
    canvas.fill({2, 2, units - 4, units - 4}, hovered == 0 ? 0xffd060 : 0xffb020, hovered == 0 ? 0xffa81e : 0xee8c00);
    // Four corners, as on such buttons everywhere.
    constexpr float from = 5.5f, to = units - 5.5f, length = 5, thick = 2;
    for (const float x : {from, to})
        for (const float y : {from, to}) {
            const float left = x == from ? from : to - length, top = y == from ? from : to - length;
            canvas.fill({left, y == from ? from : to - thick, length, thick}, 0x1a1236, 0x1a1236);
            canvas.fill({x == from ? from : to - thick, top, thick, length}, 0x1a1236, 0x1a1236);
        }
    const auto pixels = cut(canvas, 1, 1);
    gpu.show_bar(pixels.data(), bar_left, bar_top, bar_width, bar_height);
}

int item_at(int x, int y) {
    const float px = static_cast<float>(x - bar_left) / scale, py = static_cast<float>(y - bar_top) / scale;
    for (std::size_t i = 0; i < items.size(); ++i)
        if (items[i].box.contains(px, py)) return static_cast<int>(i);
    return -1;
}
}

void track::choose(Size wanted) {
    if (wanted == Size::full && size != Size::full) before_full = size;
    if (wanted != size) {
        input::release_all();
        steps.clear();
        hovered = -1;
    }
    size = wanted;
}
track::Size track::chosen() { return size; }
bool track::full() { return filling; }

void track::close() {
    there = filling = false;
    items.clear();
    drawn.clear();
    scene::widen(0);
}

bool track::update(Gpu& gpu, Gpu::Layout& now) {
    const auto time = Clock::now();
    const auto seen = gpu.track();
    // Changes of the picture and of the camera can hide it for a moment.
    constexpr auto moment = milliseconds(300);
    constexpr float clear = 0.85f; // with less, the game shows something in front of it that wants an answer
    // The pits have a small monitor with the track, which stays as it is.
    const bool shown = seen.shown && seen.width * 2 > game_width;
    if (shown) view = seen, last_seen = time;
    if (shown && seen.same >= clear) last_clear = time;
    there = now.filter == 0 && now.width > 0 && time - last_seen < moment;
    const bool was_filling = filling;
    filling = there && size == Size::full && time - last_clear < moment;
    if (filling && !was_filling) last_moved = time;
    if (was_filling && !filling) steps.clear(), input::release_all();

    now.full = filling;
    now.wide = there && !filling && size != Size::original && now.wing > 0;
    now.pointer_right = now.wide ? pointer_right : 0, now.pointer_down = now.wide ? pointer_down : 0;
    const bool mouse_elsewhere = was_filling != filling || layout.wide != now.wide;
    layout = now;
    if (filling) scene::widen(static_cast<float>(now.window_width) / static_cast<float>(std::max(now.window_height, 1)));
    else if (now.wide) scene::widen((static_cast<float>(view.width) + 2 * static_cast<float>(now.wing * game_width) / static_cast<float>(now.width)) / static_cast<float>(view.height));
    else scene::widen(0);

    if (was_filling != filling) hovered = -1;
    run_steps();
    if (filling) draw_bar(gpu);
    else if (there) draw_button(gpu);
    else if (!drawn.empty()) gpu.show_bar(nullptr, 0, 0, 0, 0), drawn.clear(), items.clear();
    return mouse_elsewhere;
}

track::Mouse track::mouse() { return {mouse_x, mouse_y}; }
std::optional<track::Mouse> track::take_mouse(int x, int y) {
    if (x != mouse_x || y != mouse_y) last_moved = Clock::now();
    mouse_x = x, mouse_y = y;
    pointer_right = pointer_down = 0;
    if (filling) {
        hovered = item_at(x, y);
        return std::nullopt;
    }
    if (!there) return Mouse{x, y};
    const int left = layout.left - layout.wing, wing = layout.wing;
    int in_x = x - left;
    const int in_y = y - layout.top;
    const auto across = [&](int units) { return wing + units * layout.width / game_width; };
    const auto down = [&](int units) { return units * layout.height / game_height; };
    if (layout.wide && in_y >= down(Gpu::wide_top) && in_y < down(Gpu::wide_bottom)) {
        const int from = across(view.left), to = across(view.left + view.width);
        // The game's pointer has to be on its own view as a whole. Gpu shows it where the mouse is.
        const auto reach = Scenery::pointer_box(0, 0);
        const bool beside = in_x < from || in_x > to - reach.right * layout.width / game_width; // the old edges of the view
        if (in_x < from - wing || in_x >= to + wing) {
            const int by = in_x < from ? wing : -wing;
            in_x += by;
            // Gpu moves these columns with the pointer, but not what of it is below them.
            if (in_y + down(reach.bottom) > down(Gpu::wide_bottom)) pointer_right = -by;
        }
        else if (beside || (in_y >= down(view.top) && in_y < down(view.top + view.height))) {
            const auto between = [](int at, int low, int high) { return std::clamp(at, low, std::max(low, high)); };
            const int at_x = (in_x - wing) * game_width / layout.width, at_y = in_y * game_height / layout.height;
            const int to_x = between(at_x, view.left - reach.left, view.left + view.width - reach.right);
            const int to_y = between(at_y, view.top - reach.top, view.top + view.height - reach.bottom);
            if (at_x != to_x || at_y != to_y) pointer_right = in_x - across(to_x), pointer_down = in_y - down(to_y);
            hovered = -1;
            return Mouse{to_x, to_y, true};
        }
    }
    hovered = item_at(in_x, in_y);
    return Mouse{in_x + left, y};
}

bool track::take_button(bool right, bool down) {
    if (!filling && !(there && hovered >= 0 && !right)) return false;
    last_moved = Clock::now();
    if (!down) return filling;
    if (right) leave();
    else if (hovered >= 0 && hovered < static_cast<int>(items.size())) items[static_cast<std::size_t>(hovered)].choose();
    return true;
}

bool track::take_key(unsigned scan_code, bool extended, bool down) {
    constexpr unsigned escape = 0x01, f11 = 0x57, arrow_left = 0x4b, arrow_right = 0x4d;
    if (!there || !down) return false;
    if (scan_code == f11 && !extended) {
        if (size == Size::full) leave();
        else enter();
        return true;
    }
    if (!filling) return false;
    if (scan_code == escape && !extended) leave();
    else if (scan_code == arrow_left) follow(-1);
    else if (scan_code == arrow_right) follow(1);
    else return false;
    return true;
}

bool track::cursor() { return filling && Clock::now() - last_moved < std::chrono::seconds(3); }
