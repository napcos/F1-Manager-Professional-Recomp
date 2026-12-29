#include "seasons.hpp"

#include "files.hpp"
#include "guest.hpp"
#include "recomp/history.hpp"

#include <algorithm>
#include <cstring>
#include <string>

namespace {
using recomp::History;
using recomp::Points;
Files* files;

std::string read(const char* name) {
    int handle = 0;
    if (!files->exists(name) || files->open(name, false, handle)) return {};
    std::string contents(files->size(name), '\0');
    std::uint32_t done = 0;
    if (files->read(handle, contents.data(), static_cast<std::uint32_t>(contents.size()), done)) done = 0;
    files->close(handle);
    contents.resize(done);
    return contents;
}
void write(const char* name, const std::string& contents) {
    int handle = 0;
    if (files->create(name, handle)) return;
    std::uint32_t done = 0;
    files->write(handle, contents.data(), static_cast<std::uint32_t>(contents.size()), done);
    files->close(handle);
}

struct Years {
    int oldest, last;
};
constexpr Years original{1995, 1996};
// Those with results before the game starts. The game looks for them one by one,
// so a file with a gap would not do.
Years years(const std::string& history) {
    const auto count = history.size() / History::season;
    if (!count || history.size() % History::season) return original;
    const auto year = [&](std::size_t number) {
        std::int32_t value;
        std::memcpy(&value, &history[number * History::season], sizeof value);
        return static_cast<int>(value);
    };
    for (std::size_t i = 0; i < count; ++i)
        if (year(i) != year(0) + static_cast<int>(i)) return original;
    if (year(0) < History::first_year || year(count - 1) > History::last_year) return original;
    return {year(0), year(count - 1)};
}
Years years_of_new_games() {
    const auto own = read(History::for_new_games);
    return own.empty() ? original : years(own);
}
Years years_of_this_game() { return years(read(History::of_this_game)); }

// What belongs to a game, where the editor puts it for new ones, and how it is
// called beside the game's own saved games. Those, unlike the ones of F10, only
// keep what was played since the start.
constexpr struct {
    const char *now, *for_new_games, *saved;
} kept[] = {{History::of_this_game, History::for_new_games, "/SAVE/STAGIONI."}, {Points::of_this_game, Points::for_new_games, "/SAVE/PUNTI."}};

void replace(const char* name, const std::string& contents) {
    files->remove(name); // only a copy; what the disc has stays
    if (!contents.empty()) write(name, contents);
}
// Copies, so that later changes in the editor do not touch the game.
void begin() {
    for (const auto& file : kept) replace(file.now, read(file.for_new_games));
}
std::string beside(const char* name, std::uint32_t saved_game) {
    auto number = std::to_string(saved_game);
    number.insert(0, number.size() < 3 ? 3 - number.size() : 0, '0');
    return name + number;
}
void save(std::uint32_t number) {
    for (const auto& file : kept) replace(beside(file.saved, number).c_str(), read(file.now));
}
// Those from before this have what is on the disc.
void load(std::uint32_t number) {
    for (const auto& file : kept) replace(file.now, read(beside(file.saved, number).c_str()));
}

int points_of(std::uint32_t place) {
    if (place >= Points::places) return 0;
    const auto own = read(Points::of_this_game);
    if (own.size() != Points::places * sizeof(std::int32_t)) return Points::original[place];
    std::int32_t value;
    std::memcpy(&value, &own[place * sizeof value], sizeof value);
    return std::clamp<int>(value, 0, Points::most);
}

void name_last(char* text) {
    const auto is_digit = [](char c) { return c >= '0' && c <= '9'; };
    const auto year = std::to_string(years_of_this_game().last);
    for (; *text; ++text) {
        const auto digits = static_cast<std::size_t>(std::find_if_not(text, text + std::strlen(text), is_digit) - text);
        if (digits == year.size()) return static_cast<void>(std::memcpy(text, year.data(), digits));
    }
}
}

void seasons::start(Files& source) { files = &source; }

void seasons::call(std::uint32_t number, Registers& r) {
    switch (number) {
    case new_game:
        begin();
        [[fallthrough]];
    case of_new_games:
        r.eax = static_cast<std::uint32_t>(years_of_new_games().last + 1);
        return;
    case first:
        r.eax = static_cast<std::uint32_t>(years_of_this_game().last + 1);
        return;
    case oldest:
        r.eax = static_cast<std::uint32_t>(years_of_this_game().oldest);
        return;
    case save:
        return ::save(r.eax);
    case load:
        return ::load(r.eax);
    case points:
        r.eax = static_cast<std::uint32_t>(points_of(r.eax / 4));
        return;
    case name_last:
        return ::name_last(guest_pointer<char>(r.eax));
    }
}
