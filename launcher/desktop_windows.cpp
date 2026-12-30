#include "desktop.hpp"
#include "recomp/launcher_link.hpp"

#include <algorithm>
#include <stdexcept>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>

namespace fs = std::filesystem;
namespace {
HWND window = nullptr;
HANDLE game = nullptr;
desktop::Listener* listener = nullptr;
std::vector<std::uint32_t> picture;
int picture_width = 0, picture_height = 0;

std::wstring wide(const std::string& text) { return fs::u8path(text).wstring(); }

void paint(HDC dc) {
    if (picture.empty()) return;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof info.bmiHeader;
    info.bmiHeader.biWidth = picture_width;
    info.bmiHeader.biHeight = -picture_height; // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    SetDIBitsToDevice(dc, 0, 0, static_cast<DWORD>(picture_width), static_cast<DWORD>(picture_height), 0, 0, 0, static_cast<UINT>(picture_height),
                      picture.data(), &info, DIB_RGB_COLORS);
}

LRESULT CALLBACK procedure(HWND w, UINT message, WPARAM value, LPARAM more) {
    switch (message) {
    case WM_CLOSE: listener->closed(); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT area;
        paint(BeginPaint(w, &area));
        EndPaint(w, &area);
        return 0;
    }
    case WM_MOUSEMOVE: listener->moved(GET_X_LPARAM(more), GET_Y_LPARAM(more)); return 0;
    case WM_LBUTTONDOWN:
        SetCapture(w); // to follow the mouse outside too
        listener->clicked(GET_X_LPARAM(more), GET_Y_LPARAM(more));
        return 0;
    case WM_LBUTTONUP:
        ReleaseCapture();
        listener->released();
        return 0;
    case WM_CHAR:
        if (value >= 32 && value != 127 && (value < 0xd800 || value > 0xdfff)) listener->typed(fs::path(std::wstring(1, static_cast<wchar_t>(value))).u8string());
        return 0;
    case WM_MOUSEWHEEL: listener->turned(-GET_WHEEL_DELTA_WPARAM(value) / WHEEL_DELTA); return 0;
    case WM_DROPFILES: {
        const auto drop = reinterpret_cast<HDROP>(value);
        std::wstring file(DragQueryFileW(drop, 0, nullptr, 0) + 1, L'\0');
        file.resize(DragQueryFileW(drop, 0, file.data(), static_cast<UINT>(file.size())));
        DragFinish(drop);
        listener->dropped(file);
        return 0;
    }
    case WM_KEYDOWN:
        switch (value) {
        case VK_UP: listener->pressed(desktop::Key::up); return 0;
        case VK_DOWN: listener->pressed(desktop::Key::down); return 0;
        case VK_LEFT: listener->pressed(desktop::Key::left); return 0;
        case VK_RIGHT: listener->pressed(desktop::Key::right); return 0;
        case VK_HOME: listener->pressed(desktop::Key::home); return 0;
        case VK_END: listener->pressed(desktop::Key::end); return 0;
        case VK_TAB: listener->pressed(desktop::Key::tab); return 0;
        case VK_BACK: listener->pressed(desktop::Key::backspace); return 0;
        case VK_DELETE: listener->pressed(desktop::Key::erase); return 0;
        case VK_RETURN: listener->pressed(desktop::Key::enter); return 0;
        case VK_ESCAPE: listener->pressed(desktop::Key::escape); return 0;
        }
    }
    return DefWindowProcW(w, message, value, more);
}

fs::path known_folder(const KNOWNFOLDERID& id) {
    wchar_t* path = nullptr;
    fs::path out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &path))) out = path;
    CoTaskMemFree(path);
    return out;
}

desktop::Answer choose(bool folder, const std::string& title, const desktop::FileType& type, const fs::path& start, fs::path& chosen) {
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) return desktop::Answer::unavailable;
    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_FORCEFILESYSTEM | (folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST));
    dialog->SetTitle(wide(title).c_str());
    const auto description = folder ? std::wstring() : wide(type.description.get());
    std::wstring patterns;
    for (const auto& extension : type.extensions) patterns += (patterns.empty() ? L"*." : L";*.") + wide(extension);
    const COMDLG_FILTERSPEC filter{description.c_str(), patterns.c_str()};
    if (!folder) dialog->SetFileTypes(1, &filter);
    IShellItem* item = nullptr;
    if (SUCCEEDED(SHCreateItemFromParsingName(start.c_str(), nullptr, IID_PPV_ARGS(&item)))) {
        dialog->SetFolder(item);
        item->Release();
    }
    const HRESULT shown = dialog->Show(window);
    auto answer = shown == HRESULT_FROM_WIN32(ERROR_CANCELLED) ? desktop::Answer::cancelled : desktop::Answer::unavailable;
    if (SUCCEEDED(shown) && SUCCEEDED(dialog->GetResult(&item))) {
        wchar_t* path = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
            chosen = path;
            answer = desktop::Answer::chosen;
            CoTaskMemFree(path);
        }
        item->Release();
    }
    dialog->Release();
    return answer;
}
}

void desktop::open(const char* title, Size units, Listener& to) {
    listener = &to;
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    SetProcessDPIAware();
    WNDCLASSW type{};
    type.style = CS_HREDRAW | CS_VREDRAW;
    type.lpfnWndProc = procedure;
    type.hInstance = GetModuleHandleW(nullptr);
    type.hCursor = LoadCursor(nullptr, IDC_ARROW);
    type.lpszClassName = L"F1ManagerLauncher";
    RegisterClassW(&type);
    const HDC screen = GetDC(nullptr);
    const int dpi = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(nullptr, screen);
    RECT size{0, 0, units.width * dpi / 96, units.height * dpi / 96};
    AdjustWindowRect(&size, WS_OVERLAPPEDWINDOW, FALSE);
    window = CreateWindowW(type.lpszClassName, wide(title).c_str(), WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT,
                           size.right - size.left, size.bottom - size.top, nullptr, nullptr, type.hInstance, nullptr);
    if (!window) throw std::runtime_error("Cannot open a window");
    DragAcceptFiles(window, TRUE);
}

desktop::Size desktop::size() {
    RECT client{};
    GetClientRect(window, &client);
    return {client.right, client.bottom};
}

void desktop::show(const std::uint32_t* pixels, int width, int height) {
    picture.assign(pixels, pixels + static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    picture_width = width;
    picture_height = height;
    const HDC dc = GetDC(window);
    paint(dc);
    ReleaseDC(window, dc);
}

void desktop::handle_events(int wait_ms) {
    MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(wait_ms), QS_ALLINPUT);
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
}

desktop::Answer desktop::choose_file(const std::string& title, const FileType& type, const fs::path& start, fs::path& chosen) {
    return choose(false, title, type, start, chosen);
}
desktop::Answer desktop::choose_folder(const std::string& title, const fs::path& start, fs::path& chosen) { return choose(true, title, {}, start, chosen); }

fs::path desktop::home() { return known_folder(FOLDERID_Profile); }
// Without an administrator's rights, and writable for the game's own files.
fs::path desktop::usual_install_folder() { return known_folder(FOLDERID_LocalAppData) / "Programs"; }
fs::path desktop::settings_folder() { return known_folder(FOLDERID_LocalAppData) / "F1ManagerLauncher"; }

fs::path desktop::own_folder() {
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return fs::path(path).parent_path();
}

void desktop::show_folder(const fs::path& folder) { ShellExecuteW(window, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

namespace {
// Starts a program with its messages in a file. Returns null when it cannot.
HANDLE start(const fs::path& program, const std::wstring& arguments, const fs::path& log) {
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    const HANDLE out = CreateFileW(log.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    if (out != INVALID_HANDLE_VALUE) {
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdOutput = startup.hStdError = out;
    }
    std::wstring line = L"\"" + program.wstring() + L"\"" + arguments;
    PROCESS_INFORMATION process{};
    const BOOL started = CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, program.parent_path().c_str(), &startup, &process);
    if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
    if (!started) return nullptr;
    CloseHandle(process.hThread);
    AllowSetForegroundWindow(ASFW_ANY); // the game's window comes to the front
    return process.hProcess;
}

// As CommandLineToArgvW reads it.
std::wstring quoted(const std::wstring& word) {
    std::wstring out = L" \"";
    std::size_t slashes = 0;
    for (const auto c : word) {
        if (c == L'"') out.append(slashes + 1, L'\\');
        slashes = c == L'\\' ? slashes + 1 : 0;
        out += c;
    }
    return out.append(slashes, L'\\') + L"\"";
}
}

namespace {
std::wstring quoted(const std::vector<std::string>& arguments) {
    std::wstring line;
    for (const auto& argument : arguments) line += quoted(fs::u8path(argument).wstring());
    return line;
}
}

void desktop::come_forward() {
    if (IsIconic(window)) ShowWindow(window, SW_RESTORE);
    SetForegroundWindow(window);
}

bool desktop::start_game(const fs::path& program, const fs::path& log) {
    SetEnvironmentVariableW(fs::path(recomp::launcher_link::variable).c_str(), std::to_wstring(GetCurrentProcessId()).c_str());
    game = start(program, {}, log);
    return game != nullptr;
}
bool desktop::game_runs() { return game != nullptr; }
std::optional<int> desktop::game_ended() {
    if (!game || WaitForSingleObject(game, 0) != WAIT_OBJECT_0) return {};
    DWORD code = 1;
    GetExitCodeProcess(game, &code);
    CloseHandle(game);
    game = nullptr;
    return static_cast<int>(code);
}

bool desktop::start_program(const fs::path& program, const fs::path& log, const std::vector<std::string>& arguments) {
    const HANDLE process = start(program, quoted(arguments), log.empty() ? fs::path("NUL") : log);
    if (!process) return false;
    DWORD code = 0;
    if (WaitForSingleObject(process, 2000) == WAIT_OBJECT_0) GetExitCodeProcess(process, &code);
    CloseHandle(process);
    return code == 0;
}

int desktop::run_program(const fs::path& program, const std::vector<std::string>& arguments, const fs::path& log) {
    const HANDLE process = start(program, quoted(arguments), log);
    if (!process) throw std::runtime_error("Cannot start " + program.u8string());
    WaitForSingleObject(process, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process, &code);
    CloseHandle(process);
    return static_cast<int>(code);
}
