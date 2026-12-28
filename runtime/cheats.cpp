#include "cheats.hpp"
#include "game.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>

namespace {
// Addresses are those of the Italian F1.EXE, as in hints/f1.
constexpr std::uint32_t turn = 0x1aba7c;    // whose turn it is, from 1
constexpr std::uint32_t sliders = 0x18ce94; // four, of the screen that improves a design

// Other editions have the same variables in the same order. Those with a value
// from the start, like the sliders, moved by another distance than the rest.
std::uint8_t* place(std::uint32_t address) {
    constexpr std::uint32_t first_without_value = 0x199ed0;
    return address < first_without_value ? game::sliders + (address - sliders) : game::turn + (static_cast<std::int32_t>(address) - static_cast<std::int32_t>(turn));
}

// A list of records in the game's data. Number 0 is never used.
struct Table {
    std::uint32_t address, size;
    int count;

    std::uint32_t at(int number, std::uint32_t field = 0) const { return address + static_cast<std::uint32_t>(number) * size + field; }
};

int get(std::uint32_t address) {
    std::int32_t value;
    std::memcpy(&value, place(address), sizeof value);
    return value;
}

void set(std::uint32_t address, int value) {
    const std::int32_t stored = value;
    std::memcpy(place(address), &stored, sizeof stored);
}

// Up to four people play in turns.
constexpr std::uint32_t player_of_turn = 0x1b496c; // the order of the players
constexpr std::uint32_t team_of_player = 0x298428;

constexpr Table teams{0x21ed4c, 0x4bc, 13};
constexpr std::uint32_t team_money = 0xe4;
// The balance sheet does not look at the money. It adds up what came in and what
// went out in the season, and these two are in its lines for the bank.
constexpr std::uint32_t credit_notes = 0x27dd98, losses = 0x27dda0;
constexpr int most_booked = 1'500'000'000;

// Each team has five departments, led by an engineer.
constexpr Table departments{0x384, 0x48, 5}; // address: from the start of the team
constexpr std::uint32_t department_motivation = 0, engineer_happiness = 4;

constexpr Table drivers{0x224d4c, 0x238, 60};
constexpr std::uint32_t driver_team = 0x5c, driver_motivation = 0xc0;

// Designs and parts are lists that end with a record of type 0.
constexpr Table designs{0x202c8c, 0x94, 400};
constexpr std::uint32_t design_done = 0x08, design_in_work = 0x0c, design_experience = 0x84, design_experience_used = 0x88;
constexpr int all_experience = 160;

// The screen that improves a design works on a copy of its points, and has a bar
// that shows them. It counts what is spent from where each slider started.
constexpr std::uint32_t screen_experience = 0x282878, screen_used = 0x282868, screen_spent = 0x2828c0;
constexpr std::uint32_t slider_starts = 0x18ceb4; // four
constexpr int slider_zero = 0xef;
constexpr std::uint32_t stars_at_start = 0x18ceac;
constexpr int most_stars = 5;
constexpr std::uint32_t bar = 0x1d27e8, bar_redraw = 0x24, bar_spent = 0x54, bar_used = 0x58, bar_experience = 0x5c;

constexpr Table parts{0x22d26c, 0x7c, 1000};
constexpr std::uint32_t part_in_work = 0x08, part_state = 0x0c;
constexpr int state_ordered = 17, state_in_stock = 14;

// The game never checks whether these lists are full, because at its own pace
// they never are. With this many records the cheats stop hurrying it.
constexpr int many_designs = 300, many_parts = 850;

// The orders being worked on, one for each building of the department.
constexpr Table design_work{0x2825f0, 4, 10}, production_work{0x283dd8, 4, 10};

constexpr std::uint32_t automatic_design = 0x2bf0c8; // the chief designer works alone

cheats::Switches active;
std::filesystem::path file;

struct Name {
    const char* name;
    bool cheats::Switches::*value;
};
constexpr Name names[] = {{"sviluppo_istantaneo", &cheats::Switches::instant_design},
                          {"produzione_istantanea", &cheats::Switches::instant_production},
                          {"esperienza_infinita", &cheats::Switches::endless_experience},
                          {"morale_piloti", &cheats::Switches::happy_drivers},
                          {"morale_staff", &cheats::Switches::happy_staff}};

// The team of the player whose turn it is, or 0.
int team() {
    const int now = get(turn);
    if (now < 1 || now > 4) return 0;
    const int player = get(player_of_turn + 4 * static_cast<std::uint32_t>(now));
    if (player < 1 || player > 4) return 0;
    const int found = get(team_of_player + 4 * static_cast<std::uint32_t>(player));
    return found > 0 && found < teams.count ? found : 0;
}

int length(const Table& list) {
    int records = 0;
    while (records + 1 < list.count && get(list.at(records + 1))) ++records;
    return records;
}

void clear(const Table& work) {
    for (int i = 0; i < work.count; ++i) set(work.at(i), 0);
}

// The points being spent on the open screen come back at once.
void refill_screen() {
    const int experience = get(screen_experience), used = get(screen_used), spent = get(screen_spent);
    // Without this bar the screen is not open. The chief designer uses the same
    // copy when he works alone, and other screens use the memory of the bar.
    if (get(bar + bar_experience) != experience || get(bar + bar_used) != used || get(bar + bar_spent) != spent) return;
    if (experience == all_experience && !used && !spent) return;
    // Nothing is spent if the sliders started where they are now. The bar has
    // one pixel for each point, so more than all points would not fit in it.
    for (std::uint32_t i = 0; i < 16; i += 4) set(slider_starts + i, get(sliders + i) - slider_zero);
    // The game gives a star for every 48 points, and there is no end of points.
    if (spent) set(stars_at_start, most_stars);
    for (const auto experience_field : {screen_experience, bar + bar_experience}) set(experience_field, all_experience);
    for (const auto spent_field : {screen_used, screen_spent, bar + bar_used, bar + bar_spent}) set(spent_field, 0);
    set(bar + bar_redraw, 1);
}

// Puts a change of the money into the balance sheet.
void book(std::int64_t change) {
    const auto notes = get(credit_notes) + change;
    set(credit_notes, static_cast<int>(std::clamp<std::int64_t>(notes, 0, most_booked)));
    if (notes < 0) set(losses, static_cast<int>(std::min<std::int64_t>(get(losses) - notes, most_booked)));
}

void refill_experience() {
    for (int i = 1; i < designs.count && get(designs.at(i)); ++i) {
        // The chief designer marks a design that cannot get better by using up
        // its points. He would try the same one forever if it got new ones.
        if (get(automatic_design) && get(designs.at(i, design_done)) && get(designs.at(i, design_experience)) == all_experience &&
            get(designs.at(i, design_experience_used)) == all_experience)
            continue;
        set(designs.at(i, design_experience), all_experience);
        set(designs.at(i, design_experience_used), 0);
    }
    refill_screen();
}

// The game does the same once a day, for orders whose time has come.
void finish_designs() {
    for (int i = 1; i < designs.count && get(designs.at(i)); ++i) {
        set(designs.at(i, design_done), 1);
        set(designs.at(i, design_in_work), 0);
    }
    clear(design_work);
}

void finish_parts() {
    for (int i = 1; i < parts.count && get(parts.at(i)); ++i) {
        if (get(parts.at(i, part_state)) == state_ordered) set(parts.at(i, part_state), state_in_stock);
        set(parts.at(i, part_in_work), 0);
    }
    clear(production_work);
}
}

void cheats::start(const std::filesystem::path& settings) {
    file = settings;
    active = {};
    std::ifstream in(file);
    std::string name;
    for (int value; in >> name >> value;)
        for (const auto& known : names)
            if (name == known.name) active.*known.value = value != 0;
}

const cheats::Switches& cheats::switches() { return active; }

bool cheats::change(const Switches& wanted) {
    active = wanted;
    apply();
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    std::ofstream out(file);
    for (const auto& known : names) out << known.name << ' ' << active.*known.value << '\n';
    out.close();
    return !out.fail();
}

bool cheats::in_game() { return team() != 0; }

int cheats::money() { return in_game() ? get(teams.at(team(), team_money)) : 0; }

void cheats::set_money(int amount) {
    if (!in_game()) return;
    const int before = money(), after = std::clamp(amount, 0, most_money);
    set(teams.at(team(), team_money), after);
    book(std::int64_t{after} - before);
}

void cheats::apply() {
    const int own = team();
    if (!own) return;
    // First the experience: whether a design is done matters for it.
    if (length(designs) < many_designs) {
        if (active.endless_experience) refill_experience();
        if (active.instant_design) finish_designs();
    }
    if (active.instant_production && length(parts) < many_parts) finish_parts();
    if (active.happy_drivers)
        for (int i = 1; i < drivers.count; ++i)
            if (get(drivers.at(i, driver_team)) == own) set(drivers.at(i, driver_motivation), 100);
    if (active.happy_staff)
        for (int i = 0; i < departments.count; ++i) {
            const auto department = teams.at(own, departments.at(i));
            set(department + department_motivation, 100);
            set(department + engineer_happiness, 100);
        }
}

void cheats::keep() {
    using Clock = std::chrono::steady_clock;
    static Clock::time_point next;
    const auto now = Clock::now();
    if (now < next) return;
    next = now + std::chrono::milliseconds(50);
    apply();
}
