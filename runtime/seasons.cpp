#include "seasons.hpp"

#include "files.hpp"
#include "guest.hpp"
#include "recomp/history.hpp"

#include <algorithm>
#include <cstring>
#include <string>

namespace {
using recomp::History;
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

// The game keeps a copy, as its F10 saves do, so that later changes in the
// editor do not touch it.
void begin() {
    const auto own = read(History::for_new_games);
    files->remove(History::of_this_game); // only a copy; that of the disc stays
    if (!own.empty()) write(History::of_this_game, own);
}

// The game's own saved games, unlike those of F10, only keep what was played
// since the start. Those from before have the seasons of the disc.
std::string seasons_of(std::uint32_t saved_game) {
    auto number = std::to_string(saved_game);
    number.insert(0, number.size() < 3 ? 3 - number.size() : 0, '0');
    return "/SAVE/STAGIONI." + number;
}
void save(std::uint32_t number) { write(seasons_of(number).c_str(), read(History::of_this_game)); }
void load(std::uint32_t number) {
    const auto own = read(seasons_of(number).c_str());
    files->remove(History::of_this_game);
    if (!own.empty()) write(History::of_this_game, own);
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
    case name_last:
        return ::name_last(guest_pointer<char>(r.eax));
    }
}
