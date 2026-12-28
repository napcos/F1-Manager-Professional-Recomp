#include "tools.hpp"

#include <chrono>
#include <cstring>
#include <fstream>
#include <iterator>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

extern "C" {
int sr_main(int argc, char** argv);
int nasm_main(int argc, char** argv);
}

namespace fs = std::filesystem;
namespace {
constexpr char option[] = "--run-tool";
constexpr auto pause = std::chrono::milliseconds(20);

std::string messages(const fs::path& log) {
    std::ifstream in(log, std::ios::binary);
    std::string text{std::istreambuf_iterator<char>(in), {}};
    if (text.size() > 2000) text.resize(2000);
    return text;
}

#ifdef _WIN32
// Returns the exit code. The arguments are plain words.
int wait_for(const std::vector<std::string>& arguments, const fs::path& folder, const fs::path& log, const std::atomic<bool>& cancel) {
    const auto program = tools::own_program().wstring();
    std::wstring line = L"\"" + program + L"\"";
    for (const auto& argument : arguments) line += L" " + std::wstring(argument.begin(), argument.end());

    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    const HANDLE out = CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ, &inherit, CREATE_ALWAYS, 0, nullptr);
    if (out == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot write to the temporary folder");
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = startup.hStdError = out;
    PROCESS_INFORMATION process{};
    const BOOL started = CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, folder.c_str(), &startup, &process);
    CloseHandle(out);
    if (!started) throw std::runtime_error("Cannot start " + arguments[1]);
    CloseHandle(process.hThread);
    while (WaitForSingleObject(process.hProcess, static_cast<DWORD>(pause.count())) == WAIT_TIMEOUT)
        if (cancel) TerminateProcess(process.hProcess, 1);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hProcess);
    return static_cast<int>(code);
}
#else
int wait_for(const std::vector<std::string>& arguments, const fs::path& folder, const fs::path& log, const std::atomic<bool>& cancel) {
    // Everything is prepared before fork, after which little is allowed.
    const auto program = tools::own_program().string();
    std::vector<char*> words{const_cast<char*>(program.c_str())};
    for (const auto& argument : arguments) words.push_back(const_cast<char*>(argument.c_str()));
    words.push_back(nullptr);
    const int out = open(log.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (out < 0) throw std::runtime_error("Cannot write to the temporary folder");
    const pid_t child = fork();
    if (child == 0) {
        dup2(out, 1);
        dup2(out, 2);
        if (chdir(folder.c_str()) == 0) execv(program.c_str(), words.data());
        _exit(127);
    }
    close(out);
    if (child < 0) throw std::runtime_error("Cannot start " + arguments[1]);
    int status = 0;
    while (waitpid(child, &status, WNOHANG) == 0) {
        if (cancel) kill(child, SIGKILL);
        std::this_thread::sleep_for(pause);
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}
#endif
}

fs::path tools::own_program() {
#ifdef _WIN32
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return path;
#else
    return fs::read_symlink("/proc/self/exe");
#endif
}

bool tools::run_as_tool(int argc, char** argv, int& code) {
    if (argc < 3 || std::strcmp(argv[1], option) != 0) return false;
    code = !std::strcmp(argv[2], "sr") ? sr_main(argc - 2, argv + 2) : nasm_main(argc - 2, argv + 2);
    return true;
}

void tools::run(const std::string& tool, const std::vector<std::string>& arguments, const fs::path& folder, const std::atomic<bool>& cancel) {
    if (cancel) throw Cancelled();
    std::vector<std::string> all{option, tool};
    all.insert(all.end(), arguments.begin(), arguments.end());
    const auto log = folder / (tool + ".log");
    const int code = wait_for(all, folder, log, cancel);
    if (cancel) throw Cancelled();
    if (code != 0) throw std::runtime_error(tool + " failed (" + std::to_string(code) + "): " + messages(log));
}
