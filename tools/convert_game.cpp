// Builds the game without the launcher's window:
//   convert-game <iso or cue> <runtime> <program>
// Or converts any DOS LE program into an image that the runtime can place:
//   convert-game --image <exe> <hints folder> <image>
#include "convert.hpp"
#include "install.hpp"
#include "payload.hpp"
#include "tools.hpp"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace fs = std::filesystem;
namespace {
void make_image(const fs::path& program, const fs::path& hints, const fs::path& to) {
    TextFiles files;
    for (const auto& entry : fs::directory_iterator(hints)) {
        std::ifstream in(entry.path(), std::ios::binary);
        files[entry.path().filename().string()] = {std::istreambuf_iterator<char>(in), {}};
    }
    auto work = to;
    work += ".work";
    fs::remove_all(work);
    fs::create_directories(work);
    const std::atomic<bool> cancel{false};
    const auto image = link({convert(recomp::read_file(program), files, payload::includes(), work, cancel)}).write();
    std::ofstream out(to, std::ios::binary);
    out.write(reinterpret_cast<const char*>(image.data()), static_cast<std::streamsize>(image.size()));
    if (!out.flush()) throw std::runtime_error("Cannot write " + to.string());
    fs::remove_all(work);
}
}

int main(int argc, char** argv) {
    int code;
    if (tools::run_as_tool(argc, argv, code)) return code;
    try {
        if (argc == 5 && !std::strcmp(argv[1], "--image")) {
            make_image(argv[2], argv[3], argv[4]);
        } else if (argc == 4) {
            DiscSource disc(argv[1]);
            const auto runtime = recomp::read_file(argv[2]);
            const std::atomic<bool> cancel{false};
            if (!install::write_program(disc, runtime.data(), runtime.size(), argv[3], [](auto) {}, cancel)) {
                std::fprintf(stderr, "The code of the game moved, so games saved with F10 in earlier versions no longer load.\n"
                                     "Put changes to it into corrections.sci, not into the other files in \"hints\".\n");
                fs::remove(argv[3]);
                return 1;
            }
        } else {
            std::fprintf(stderr, "Usage: convert-game <iso or cue> <runtime> <program>\n"
                                 "       convert-game --image <exe> <hints folder> <image>\n");
            return 2;
        }
    } catch (const std::exception& e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
