#include "desktop.hpp"
#include "recomp/launcher_link.hpp"

#include <SDL.h>

#include <cctype>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <future>
#include <stdexcept>
#include <sys/wait.h>
#include <unistd.h>

namespace fs = std::filesystem;
namespace {
SDL_Window* window = nullptr;
SDL_Renderer* renderer = nullptr;
SDL_Texture* texture = nullptr;
pid_t game = 0;
desktop::Size texture_size{};
desktop::Listener* listener = nullptr;

SDL_Point in_pixels(int x, int y) {
    int width = 0, height = 0;
    SDL_GetWindowSize(window, &width, &height);
    const auto pixels = desktop::size();
    return {x * pixels.width / std::max(width, 1), y * pixels.height / std::max(height, 1)};
}

void paint() {
    SDL_RenderClear(renderer);
    if (texture) SDL_RenderCopy(renderer, texture, nullptr, nullptr);
    SDL_RenderPresent(renderer);
}

void handle(const SDL_Event& event) {
    switch (event.type) {
    case SDL_QUIT: return listener->closed();
    case SDL_WINDOWEVENT:
        if (event.window.event == SDL_WINDOWEVENT_EXPOSED) paint();
        return;
    case SDL_MOUSEMOTION: {
        const auto at = in_pixels(event.motion.x, event.motion.y);
        return listener->moved(at.x, at.y);
    }
    case SDL_MOUSEBUTTONDOWN: {
        if (event.button.button != SDL_BUTTON_LEFT) return;
        const auto at = in_pixels(event.button.x, event.button.y);
        SDL_CaptureMouse(SDL_TRUE);
        return listener->clicked(at.x, at.y);
    }
    case SDL_MOUSEBUTTONUP:
        if (event.button.button != SDL_BUTTON_LEFT) return;
        SDL_CaptureMouse(SDL_FALSE);
        return listener->released();
    case SDL_TEXTINPUT: return listener->typed(event.text.text);
    case SDL_MOUSEWHEEL: return listener->turned(-event.wheel.y);
    case SDL_DROPFILE: {
        const fs::path file = event.drop.file;
        SDL_free(event.drop.file);
        return listener->dropped(file);
    }
    case SDL_KEYDOWN:
        switch (event.key.keysym.sym) {
        case SDLK_UP: return listener->pressed(desktop::Key::up);
        case SDLK_DOWN: return listener->pressed(desktop::Key::down);
        case SDLK_LEFT: return listener->pressed(desktop::Key::left);
        case SDLK_RIGHT: return listener->pressed(desktop::Key::right);
        case SDLK_HOME: return listener->pressed(desktop::Key::home);
        case SDLK_END: return listener->pressed(desktop::Key::end);
        case SDLK_TAB: return listener->pressed(desktop::Key::tab);
        case SDLK_BACKSPACE: return listener->pressed(desktop::Key::backspace);
        case SDLK_DELETE: return listener->pressed(desktop::Key::erase);
        case SDLK_RETURN: case SDLK_KP_ENTER: return listener->pressed(desktop::Key::enter);
        case SDLK_ESCAPE: return listener->pressed(desktop::Key::escape);
        }
    }
}

std::string environment(const char* name) {
    const char* value = std::getenv(name);
    return value ? value : "";
}

fs::path find_program(const std::string& name) {
    const auto folders = environment("PATH");
    for (std::size_t at = 0; at <= folders.size();) {
        const auto end = std::min(folders.find(':', at), folders.size());
        const auto path = fs::path(folders.substr(at, end - at)) / name;
        if (end > at && access(path.c_str(), X_OK) == 0) return path;
        at = end + 1;
    }
    return {};
}

std::vector<char*> pointers(const std::vector<std::string>& words) {
    std::vector<char*> out;
    for (const auto& word : words) out.push_back(const_cast<char*>(word.c_str()));
    out.push_back(nullptr);
    return out;
}

// Runs a dialog program. What it prints is the file.
desktop::Answer ask(const std::vector<std::string>& words, fs::path& chosen) {
    const auto arguments = pointers(words);
    int ends[2];
    if (pipe2(ends, O_CLOEXEC) != 0) return desktop::Answer::unavailable;
    const pid_t child = fork();
    if (child == 0) {
        dup2(ends[1], 1);
        execv(arguments[0], arguments.data());
        _exit(127);
    }
    close(ends[1]);
    if (child < 0) {
        close(ends[0]);
        return desktop::Answer::unavailable;
    }
    auto answer = std::async(std::launch::async, [&] {
        std::string text;
        char part[4096];
        for (;;) {
            const auto size = read(ends[0], part, sizeof part);
            if (size > 0) text.append(part, static_cast<std::size_t>(size));
            else if (size == 0 || errno != EINTR) return text;
        }
    });
    // The window stays painted, but takes no input until the dialog ends.
    while (answer.wait_for(std::chrono::milliseconds(20)) != std::future_status::ready) {
        for (SDL_Event event; SDL_PollEvent(&event);)
            if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_EXPOSED) paint();
            else if (event.type == SDL_DROPFILE) SDL_free(event.drop.file);
    }
    auto text = answer.get();
    close(ends[0]);
    int status = 0;
    waitpid(child, &status, 0);
    while (!text.empty() && text.back() == '\n') text.pop_back();
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0 && !text.empty()) {
        chosen = text;
        return desktop::Answer::chosen;
    }
    return WIFEXITED(status) && WEXITSTATUS(status) <= 1 ? desktop::Answer::cancelled : desktop::Answer::unavailable;
}

// Dialogs have no common place on Linux: KDE and GNOME bring a program each.
desktop::Answer choose(bool folder, const std::string& title, const desktop::FileType& type, const fs::path& start, fs::path& chosen) {
    // Either case, because the filters tell them apart.
    std::string patterns;
    for (const auto& extension : type.extensions) {
        patterns += (patterns.empty() ? "*." : " *.") + extension + " *.";
        for (const char c : extension) patterns += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    const auto kdialog = [&] {
        const auto program = find_program("kdialog");
        if (program.empty()) return desktop::Answer::unavailable;
        if (folder) return ask({program, "--title", title, "--getexistingdirectory", start}, chosen);
        return ask({program, "--title", title, "--getopenfilename", start, std::string(type.description.get()) + " (" + patterns + ")"}, chosen);
    };
    const auto zenity = [&] {
        const auto program = find_program("zenity");
        if (program.empty()) return desktop::Answer::unavailable;
        std::vector<std::string> words{program, "--file-selection", "--title=" + title, "--filename=" + (start / "").string()};
        if (folder) words.push_back("--directory");
        else words.push_back("--file-filter=" + std::string(type.description.get()) + " | " + patterns);
        return ask(words, chosen);
    };
    const bool kde = environment("XDG_CURRENT_DESKTOP").find("KDE") != std::string::npos;
    const auto answer = kde ? kdialog() : zenity();
    if (answer != desktop::Answer::unavailable) return answer;
    return kde ? zenity() : kdialog();
}

// Starts a program that outlives this one. Returns its process.
pid_t start(const std::vector<std::string>& words, const fs::path& folder, const fs::path& log) {
    const auto arguments = pointers(words);
    const int out = open(log.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    const pid_t child = fork();
    if (child == 0) {
        setsid();
        if (out >= 0) dup2(out, 1), dup2(out, 2);
        if (chdir(folder.c_str()) == 0) execv(arguments[0], arguments.data());
        _exit(127);
    }
    if (out >= 0) close(out);
    return child;
}
}

void desktop::open(const char* title, Size units, Listener& to) {
    listener = &to;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
    if (SDL_Init(SDL_INIT_VIDEO) != 0) throw std::runtime_error(SDL_GetError());
    window = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, units.width, units.height, SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (window) renderer = SDL_CreateRenderer(window, -1, 0);
    if (!renderer) throw std::runtime_error(SDL_GetError());
    SDL_SetWindowMinimumSize(window, units.width / 2, units.height / 2);
    SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
    SDL_StartTextInput();
}

desktop::Size desktop::size() {
    Size size{0, 0};
    SDL_GetRendererOutputSize(renderer, &size.width, &size.height);
    return size;
}

void desktop::show(const std::uint32_t* pixels, int width, int height) {
    if (!texture || texture_size.width != width || texture_size.height != height) {
        if (texture) SDL_DestroyTexture(texture);
        texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, width, height);
        texture_size = {width, height};
    }
    SDL_UpdateTexture(texture, nullptr, pixels, width * 4);
    paint();
}

void desktop::handle_events(int wait_ms) {
    SDL_Event event;
    if (!SDL_WaitEventTimeout(&event, wait_ms)) return;
    do handle(event);
    while (SDL_PollEvent(&event));
}

desktop::Answer desktop::choose_file(const std::string& title, const FileType& type, const fs::path& start, fs::path& chosen) {
    return choose(false, title, type, start, chosen);
}
desktop::Answer desktop::choose_folder(const std::string& title, const fs::path& start, fs::path& chosen) { return choose(true, title, {}, start, chosen); }

fs::path desktop::home() {
    const auto home = environment("HOME");
    return home.empty() ? fs::path("/") : fs::path(home);
}
fs::path desktop::usual_install_folder() { return home() / "Games"; }
fs::path desktop::settings_folder() {
    const auto config = environment("XDG_CONFIG_HOME");
    return (config.empty() ? home() / ".config" : fs::path(config)) / "f1-manager-launcher";
}
fs::path desktop::own_folder() { return fs::read_symlink("/proc/self/exe").parent_path(); }

void desktop::show_folder(const fs::path& folder) {
    const auto program = find_program("xdg-open");
    if (!program.empty()) start({program, folder}, folder, "/dev/null");
}

int desktop::run_program(const fs::path& program, const std::vector<std::string>& arguments, const fs::path& log) {
    std::vector<std::string> words{program};
    words.insert(words.end(), arguments.begin(), arguments.end());
    const int out = ::open(log.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (out >= 0) dup2(out, 1), dup2(out, 2);
    if (chdir(program.parent_path().c_str()) == 0) execv(program.c_str(), pointers(words).data());
    throw std::runtime_error("Cannot start " + program.string());
}

void desktop::come_forward() {
    if (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) SDL_RestoreWindow(window);
    SDL_RaiseWindow(window);
}

bool desktop::start_game(const fs::path& program, const fs::path& log) {
    setenv(recomp::launcher_link::variable, std::to_string(getpid()).c_str(), 1);
    const pid_t child = start({program}, program.parent_path(), log);
    if (child < 0) return false;
    game = child;
    return true;
}
bool desktop::game_runs() { return game > 0; }
std::optional<int> desktop::game_ended() {
    int status = 0;
    if (game <= 0 || waitpid(game, &status, WNOHANG) != game) return {};
    game = 0;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128;
}

bool desktop::start_program(const fs::path& program, const fs::path& log, const std::vector<std::string>& arguments) {
    std::vector<std::string> words{program};
    words.insert(words.end(), arguments.begin(), arguments.end());
    const pid_t child = start(words, program.parent_path(), log.empty() ? "/dev/null" : log);
    if (child < 0) return false;
    for (int i = 0; i < 100; ++i) {
        int status = 0;
        if (waitpid(child, &status, WNOHANG) == child) return WIFEXITED(status) && WEXITSTATUS(status) == 0;
        SDL_PumpEvents();
        SDL_Delay(20);
    }
    return true;
}
