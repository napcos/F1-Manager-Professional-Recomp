#include "command_line.hpp"

#include "desktop.hpp"
#include "edition.hpp"
#include "installation.hpp"
#include "recomp/language.hpp"

#include <algorithm>
#include <cstdio>
#include <exception>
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
namespace {
// In UTF-8, which main does not get on Windows.
std::vector<std::string> arguments(int argc, char** argv) {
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

int prepare(const fs::path& folder, fs::path disc, const fs::path& backgrounds) {
    if (install::is_current(folder, disc, backgrounds)) {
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

    const struct {
        const char* label;
        float share; // of the time, roughly
    } steps[] = {{tr("Controllo del disco", "Checking the disc"), 0.02f},
                 {tr("Conversione del gioco per il tuo computer", "Converting the game for your computer"), 0.5f},
                 {tr("Scrittura del gioco", "Writing the game"), 0.3f},
                 {tr("Copia della musica", "Copying the music"), has_music ? 0.3f : 0},
                 {tr("Copia della grafica HD", "Copying the HD graphics"), backgrounds.empty() ? 0 : 0.1f}};
    float all = 0;
    for (const auto& step : steps) all += step.share;
    std::string shown;
    const std::atomic<bool> cancel{false};
    installation::run(disc, backgrounds, folder, [&](install::Progress progress) {
        const auto now = static_cast<std::size_t>(progress.step);
        float before = 0;
        for (std::size_t i = 0; i < now; ++i) before += steps[i].share;
        char number[16];
        const int hundredths = static_cast<int>((before + steps[now].share * std::max(progress.done, 0.f)) / all * 100);
        std::snprintf(number, sizeof number, "%d.%02d", hundredths / 100, hundredths % 100);
        const auto line = std::string("progress ") + number + " " + steps[now].label;
        if (line != shown) say(line);
        shown = line;
    }, cancel);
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
            const auto disc = take(words, "--game"), backgrounds = take(words, "--backgrounds");
            if (!words.empty()) throw std::runtime_error("Unknown option " + words[0]);
            code = prepare(folder, disc, backgrounds);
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
