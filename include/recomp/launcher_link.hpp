#pragma once
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

// How the game opens the launcher's editor in place of its own old one. A
// launcher that started the game waits for it, tells it so with an environment
// variable, and opens the editor when the game ends with a code of its own.
// Otherwise the game starts the launcher that last had to do with it, whose
// path is in a file, with an option and the game's folder.
namespace recomp::launcher_link {
constexpr char variable[] = "F1_LAUNCHER_PROCESS"; // its number, in case it ended meanwhile
constexpr int editor_code = 77;
constexpr char editor_option[] = "--editor";

inline std::filesystem::path file(const std::filesystem::path& data) { return data / "menu" / "launcher.txt"; }
inline std::filesystem::path read(const std::filesystem::path& data) {
    std::ifstream in(file(data), std::ios::binary);
    return std::filesystem::u8path(std::string(std::istreambuf_iterator<char>(in), {}));
}
inline void write(const std::filesystem::path& data, const std::filesystem::path& launcher) {
    std::error_code ignored;
    std::filesystem::create_directories(data / "menu", ignored);
    std::ofstream(file(data), std::ios::binary) << launcher.u8string();
}
}
