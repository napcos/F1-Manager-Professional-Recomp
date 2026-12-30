#pragma once
#include "recomp/language.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// The launcher's window and what else it needs from the system, made with the
// Windows API or, elsewhere, SDL 2.
namespace desktop {
enum class Key { up, down, left, right, home, end, tab, enter, escape, backspace, erase };

// Places are in pixels of the window.
class Listener {
public:
    virtual ~Listener() = default;
    virtual void moved(int x, int y) = 0;
    virtual void clicked(int x, int y) = 0;
    virtual void released() = 0; // the mouse button
    virtual void turned(int steps) = 0; // the wheel, positive towards the user
    virtual void pressed(Key key) = 0;
    virtual void typed(const std::string& text) = 0; // UTF-8, also a space
    virtual void dropped(const std::filesystem::path& file) = 0;
    virtual void closed() = 0;
};

struct Size {
    int width, height;
};
void open(const char* title, Size units, Listener& listener); // throws when that is not possible
Size size();
// Top-down rows of 0xffRRGGBB, as large as the window.
void show(const std::uint32_t* pixels, int width, int height);
void handle_events(int wait_ms);
void come_forward(); // the window, before those of other programs

// The system's own dialogs.
enum class Answer { chosen, cancelled, unavailable };
struct FileType {
    recomp::Text description;
    std::vector<std::string> extensions; // without a dot, in lower case
};
Answer choose_file(const std::string& title, const FileType& type, const std::filesystem::path& start, std::filesystem::path& chosen);
Answer choose_folder(const std::string& title, const std::filesystem::path& start, std::filesystem::path& chosen);

std::filesystem::path home();
std::filesystem::path usual_install_folder(); // for games of this user
std::filesystem::path settings_folder();
std::filesystem::path own_folder(); // where the launcher is
void show_folder(const std::filesystem::path& folder);

// Starts a program in its folder, with its messages in a file, if any. Returns after
// a moment: true when it still runs or ended well.
bool start_program(const std::filesystem::path& program, const std::filesystem::path& log, const std::vector<std::string>& arguments = {});
// The same for the game, which this process then follows. Only one at a time.
bool start_game(const std::filesystem::path& program, const std::filesystem::path& log);
bool game_runs();
std::optional<int> game_ended(); // once, with its exit code
// The same with arguments in UTF-8, for as long as the program runs. Returns
// its exit code. On Linux it takes the place of this process.
int run_program(const std::filesystem::path& program, const std::vector<std::string>& arguments, const std::filesystem::path& log);
}
