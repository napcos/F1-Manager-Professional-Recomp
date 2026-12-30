#include "new_editor.hpp"

#include "memory.hpp"
#include "recomp/launcher_link.hpp"

#include <cctype>
#include <cstdlib>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <csignal>
#include <unistd.h>
#endif

namespace fs = std::filesystem;
namespace shared = recomp::launcher_link;
namespace {
fs::path folder, kept;

bool launcher_waits() {
    const char* number = std::getenv(shared::variable);
    const long process = number ? std::atol(number) : 0;
    if (process <= 0) return false;
#ifdef _WIN32
    const HANDLE launcher = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(process));
    if (!launcher) return false;
    const bool runs = WaitForSingleObject(launcher, 0) == WAIT_TIMEOUT;
    CloseHandle(launcher);
    if (runs) AllowSetForegroundWindow(static_cast<DWORD>(process));
    return runs;
#else
    return kill(static_cast<pid_t>(process), 0) == 0;
#endif
}

bool start_launcher() {
    const auto launcher = shared::read(kept);
    std::error_code error;
    if (launcher.empty() || !fs::is_regular_file(launcher, error)) return false;
#ifdef _WIN32
    std::wstring line = L"\"" + launcher.wstring() + L"\" " + fs::path(shared::editor_option).wstring() + L" \"" + folder.wstring() + L"\"";
    SetEnvironmentVariableW(memory::mark, nullptr); // the launcher may start a game
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(launcher.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, launcher.parent_path().c_str(), &startup, &process)) return false;
    AllowSetForegroundWindow(process.dwProcessId);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
#else
    if (access(launcher.c_str(), X_OK) != 0) return false;
    const pid_t child = fork();
    if (child == 0) {
        setsid();
        execl(launcher.c_str(), launcher.c_str(), shared::editor_option, folder.c_str(), static_cast<char*>(nullptr));
        _exit(127);
    }
    return child > 0;
#endif
}
}

void new_editor::start(const fs::path& program, const fs::path& data) {
    folder = fs::absolute(program).parent_path();
    kept = fs::absolute(data);
}

void new_editor::opened(const std::string& name) {
    constexpr char first[] = "EDFAHRER.HLP"; // the help of its page for drivers
    constexpr std::size_t length = sizeof first - 1;
    if (name.size() < length) return;
    for (std::size_t i = 0; i < length; ++i)
        if (std::toupper(static_cast<unsigned char>(name[name.size() - length + i])) != first[i]) return;
    if (launcher_waits()) std::exit(shared::editor_code);
    if (start_launcher()) std::exit(0);
}
