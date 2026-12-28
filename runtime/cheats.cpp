#include "cheats.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>

extern "C" std::uint8_t guest_data[];

namespace {
// Addresses are those of F1.EXE, as in hints/f1. Its data starts here.
constexpr std::uint32_t data_start = 0x180000;

// A list of records in the game's data. Number 0 is never used.
struct Table {
    std::uint32_t address, size;
    int count;

    std::uint32_t at(int number, std::uint32_t field = 0) const { return address + static_cast<std::uint32_t>(number) * size + field; }
};

int get(std::uint32_t address) {
    std::int32_t value;
    std::memcpy(&value, guest_data + (address - data_start), sizeof value);
    return value;
}

void set(std::uint32_t address, int value) {
    const std::int32_t stored = value;
    std::memcpy(guest_data + (address - data_start), &stored, sizeof stored);
}

// Up to four people play in turns.
constexpr std::uint32_t turn = 0x1aba7c;           // whose turn it is, from 1
constexpr std::uint32_t player_of_turn = 0x1b496c; // the order of the players
constexpr std::uint32_t team_of_player = 0x298428;

constexpr Table teams{0x21ed4c, 0x4bc, 13};
constexpr std::uint32_t team_money = 0xe4;
// Each team has five departments, led by an engineer.
constexpr Table departments{0x384, 0x48, 5}; // address: from the start of the team
constexpr std::uint32_t department_motivation = 0, engineer_happiness = 4;

constexpr Table drivers{0x224d4c, 0x238, 60};
constexpr std::uint32_t driver_team = 0x5c, driver_motivation = 0xc0;

// Designs and parts are lists that end with a record of type 0.
constexpr Table designs{0x202c8c, 0x94, 400};
constexpr std::uint32_t design_done = 0x08, design_in_work = 0x0c, design_experience = 0x84, design_experience_used = 0x88;
constexpr int all_experience = 160;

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
    if (in_game()) set(teams.at(team(), team_money), std::clamp(amount, 0, most_money));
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
