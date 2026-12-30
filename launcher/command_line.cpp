#include "command_line.hpp"

#include "desktop.hpp"
#include "download.hpp"
#include "edition.hpp"
#include "installation.hpp"
#include "upscalers.hpp"
#include "recomp/language.hpp"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace fs = std::filesystem;
using recomp::tr;

std::vector<std::string> command_line::arguments(int argc, char** argv) {
#ifdef _WIN32
    std::vector<std::string> found;
    int count = 0;
    if (auto* const words = CommandLineToArgvW(GetCommandLineW(), &count)) {
        for (int i = 1; i < count; ++i) found.push_back(fs::path(words[i]).u8string());
        LocalFree(words);
        return found;
    }
#endif
    return {argv + 1, argv + argc};
}

namespace {
void say(const std::string& line) {
    std::printf("%s\n", line.c_str());
    std::fflush(stdout);
}

// Takes "--name=value" out of the arguments.
fs::path take(std::vector<std::string>& words, const std::string& name) {
    fs::path value;
    for (auto it = words.begin(); it != words.end();) {
        if (it->compare(0, name.size() + 1, name + "=") != 0) {
            ++it;
            continue;
        }
        value = fs::u8path(it->substr(name.size() + 1));
        it = words.erase(it);
    }
    return value;
}

// Easy Setup shows this next to the file. "input" is its id in recomplauncher.json.
int refuse(const char* input, const std::exception& e) {
    say(std::string("wrong-input ") + input + " " + e.what());
    return 1;
}

// After the game, which can be played whether this works or not. Its part of
// the progress is between these hundredths.
void get(bool films, const fs::path& folder, int from, int to) {
    const std::atomic<bool> cancel{false};
    int shown = -1;
    const auto report = [&](std::uint64_t done, std::uint64_t all) {
        const int part = from + (all ? static_cast<int>(done * static_cast<std::uint64_t>(to - from) / all) : 0);
        if (part == shown) return;
        shown = part;
        char number[16];
        std::snprintf(number, sizeof number, "%d.%02d", part / 100, part % 100);
        say(std::string("progress ") + number + " " + (films ? tr("Scarico i filmati HD", "Downloading the HD films") : tr("Scarico la grafica HD", "Downloading the HD graphics")));
    };
    const auto edition = [&] {
        DiscSource disc(folder / install::program_name);
        return recognize(disc).edition;
    };
    try {
        if (films) download::films(folder, report, cancel);
        else download::backgrounds(edition(), folder, report, cancel);
    } catch (const std::exception& e) {
        std::error_code error;
        if (!fs::is_regular_file(folder / (films ? install::films_name : install::backgrounds_name), error)) throw;
        say(std::string(films ? tr("Restano i filmati HD di prima. ", "The earlier HD films stay. ") : tr("Resta la grafica HD di prima. ", "The earlier HD graphics stay. ")) + e.what());
    }
}

// DLSS or FSR 4, the same way. The game is ready without them, so that a
// failure is only told.
void get(const upscalers::Upscaler& upscaler, const fs::path& folder, int from, int to) {
    if (upscalers::installed(upscaler, folder)) return;
    const std::atomic<bool> cancel{false};
    int shown = -1;
    try {
        upscalers::install(upscaler, folder, [&](std::uint64_t done, std::uint64_t all) {
            const int part = from + (all ? static_cast<int>(done * static_cast<std::uint64_t>(to - from) / all) : 0);
            if (part == shown) return;
            shown = part;
            char number[16];
            std::snprintf(number, sizeof number, "%d.%02d", part / 100, part % 100);
            say(std::string("progress ") + number + " " + tr("Scarico ", "Downloading ") + upscaler.name);
        }, cancel);
    } catch (const std::exception& e) {
        say(std::string(upscaler.name) + ": " + e.what());
    }
}

struct Downloads {
    bool backgrounds, films;
    std::vector<const upscalers::Upscaler*> upscalers;
};
int prepare(const fs::path& folder, fs::path disc, const fs::path& backgrounds, const fs::path& films, const Downloads& wanted) {
    // A file that the player chose comes first.
    std::vector<std::function<void(int, int)>> all_downloads;
    if (wanted.backgrounds && backgrounds.empty()) all_downloads.push_back([&](int from, int to) { get(false, folder, from, to); });
    if (wanted.films && films.empty()) all_downloads.push_back([&](int from, int to) { get(true, folder, from, to); });
    for (const auto* upscaler : wanted.upscalers) all_downloads.push_back([&folder, upscaler](int from, int to) { get(*upscaler, folder, from, to); });
    // Each download gets as much of the progress as the game, when that is made.
    const auto downloads = [&](int from) {
        const int count = static_cast<int>(all_downloads.size());
        for (int i = 0; i < count; ++i) all_downloads[static_cast<std::size_t>(i)](from + (100 - from) * i / count, from + (100 - from) * (i + 1) / count);
    };
    if (install::is_current(folder, disc, backgrounds, films)) {
        downloads(0);
        say("progress 1 Already built");
        return 0;
    }
    const auto installed = folder / install::program_name;
    if (disc.empty()) {
        if (std::error_code error; !fs::is_regular_file(installed, error)) {
            say(tr("Manca il gioco: scegli l'immagine del tuo CD.", "There is no game yet: choose the image of your CD."));
            return 1;
        }
        disc = installed;
    }
    bool has_music = false;
    try {
        DiscSource source(disc);
        recognize(source);
        has_music = !source.audio().empty();
    } catch (const std::exception& e) {
        return refuse("game", e);
    }
    try {
        if (!backgrounds.empty()) install::check_backgrounds(backgrounds);
    } catch (const std::exception& e) {
        return refuse("hd", e);
    }
    try {
        if (!films.empty()) install::check_films(films);
    } catch (const std::exception& e) {
        return refuse("films", e);
    }

    const struct {
        const char* label;
        float share; // of the time, roughly
    } steps[] = {{tr("Controllo del disco", "Checking the disc"), 0.02f},
                 {tr("Conversione del gioco per il tuo computer", "Converting the game for your computer"), 0.5f},
                 {tr("Scrittura del gioco", "Writing the game"), 0.3f},
                 {tr("Copia della musica", "Copying the music"), has_music ? 0.3f : 0},
                 {tr("Copia della grafica HD", "Copying the HD graphics"), backgrounds.empty() ? 0 : 0.1f},
                 {tr("Copia dei filmati HD", "Copying the HD films"), films.empty() ? 0 : 0.2f},
                 {tr("Preparazione degli shader", "Preparing the shaders"), 0.05f}};
    float all = 0;
    for (const auto& step : steps) all += step.share;
    std::string shown;
    const std::atomic<bool> cancel{false};
    const int part = 100 / (1 + static_cast<int>(all_downloads.size()));
    installation::run(disc, backgrounds, films, folder, [&](install::Progress progress) {
        const auto now = static_cast<std::size_t>(progress.step);
        float before = 0;
        for (std::size_t i = 0; i < now; ++i) before += steps[i].share;
        char number[16];
        const int hundredths = static_cast<int>((before + steps[now].share * std::max(progress.done, 0.f)) / all * static_cast<float>(part));
        std::snprintf(number, sizeof number, "%d.%02d", hundredths / 100, hundredths % 100);
        const auto line = std::string("progress ") + number + " " + steps[now].label;
        if (line != shown) say(line);
        shown = line;
    }, cancel);
    downloads(part);
    say(std::string("progress 1 ") + tr("Gioco pronto", "The game is ready"));
    return 0;
}
}

bool command_line::run(int argc, char** argv, int& code) {
    auto words = arguments(argc, argv);
    const auto has = [&](const char* name) {
        const auto it = std::find(words.begin(), words.end(), name);
        if (it == words.end()) return false;
        words.erase(it);
        return true;
    };
    const bool preparing = has("--prepare");
    if (!preparing && !has("--play")) return false;
    recomp::language = recomp::system_language();
    code = 1;
    try {
        auto folder = take(words, "--folder");
        if (folder.empty()) folder = installation::game_folder();
        if (folder.empty()) throw std::runtime_error("--folder=<folder> is missing");
        folder = fs::absolute(folder);
        if (preparing) {
            Downloads downloads{has("--download-backgrounds"), has("--download-films"), {}};
            const bool dlss = has("--download-dlss"), fsr = has("--download-fsr"); // AMD has none for Linux
            for (const auto& upscaler : upscalers::all())
                if (std::strcmp(upscaler.id, "dlss") == 0 ? dlss : fsr) downloads.upscalers.push_back(&upscaler);
            const auto disc = take(words, "--game"), backgrounds = take(words, "--backgrounds"), films = take(words, "--films");
            if (!words.empty()) throw std::runtime_error("Unknown option " + words[0]);
            code = prepare(folder, disc, backgrounds, films, downloads);
        } else if (const auto program = folder / install::program_name; fs::is_regular_file(program)) {
            code = desktop::run_program(program, words, folder / "f1.log");
        } else {
            say(tr("Il gioco non è ancora installato.", "The game is not installed yet."));
            code = not_installed;
        }
    } catch (const std::exception& e) {
        say(e.what());
    }
    return true;
}
