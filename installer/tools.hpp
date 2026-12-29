#pragma once
#include <atomic>
#include <chrono>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

// SR and NASM are command line programs that end on an error. They are part
// of this program, which starts itself again to run one of them.
namespace tools {
// For the start of main: runs a tool if this process is there for that.
// Returns false otherwise, or the tool's result in "code".
bool run_as_tool(int argc, char** argv, int& code);

std::filesystem::path own_program();

struct Cancelled : std::runtime_error {
    Cancelled() : std::runtime_error("Cancelled") {}
};

// Runs "sr" or "nasm" in a folder and waits. File names in the arguments are
// relative to it, so they need no particular character set. Throws with the
// tool's messages when it fails.
void run(const std::string& tool, const std::vector<std::string>& arguments, const std::filesystem::path& folder, const std::atomic<bool>& cancel);

// Runs another program in its folder, with its messages in a file, for at most
// this long. Returns its exit code, or a negative number without one.
int run_program(const std::filesystem::path& program, const std::vector<std::string>& arguments, const std::filesystem::path& log, std::chrono::seconds limit,
                const std::atomic<bool>& cancel);
}
