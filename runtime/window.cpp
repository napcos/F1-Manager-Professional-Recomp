#include "window.hpp"

#ifdef _WIN32
#include "input.hpp"
#include "stretch.hpp"

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>

#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <vector>

namespace {
HWND handle = nullptr;

struct Picture {
    std::vector<std::uint8_t> pixels;
    int width = 0, height = 0;
};

// What the game's thread hands to the one that paints.
struct Shared {
    std::mutex mutex;
    std::condition_variable changed;
    Picture picture;
    bool repaint = false;
};
Shared& shared = *new Shared; // never destroyed: the painter runs until the program ends

// The picture keeps the 4:3 shape of the monitors of the time.
RECT target() {
    RECT client;
    GetClientRect(handle, &client);
    const int width = std::min<int>(client.right, client.bottom * 4 / 3), height = width * 3 / 4;
    const int left = (client.right - width) / 2, top = (client.bottom - height) / 2;
    return {left, top, left + width, top + height};
}

void paint(HDC dc, const Picture& picture) {
    static Stretcher stretcher;
    RECT client;
    GetClientRect(handle, &client);
    const RECT to = target();
    const auto black = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    const int width = to.right - to.left, height = to.bottom - to.top;
    if (picture.pixels.empty() || width <= 0 || height <= 0) {
        FillRect(dc, &client, black);
        return;
    }
    const RECT bars[] = {{0, 0, client.right, to.top}, {0, to.bottom, client.right, client.bottom},
                         {0, to.top, to.left, to.bottom}, {to.right, to.top, client.right, to.bottom}};
    for (const auto& bar : bars) FillRect(dc, &bar, black);
    const auto& pixels = stretcher.run(picture.pixels.data(), picture.width, picture.height, width, height);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof info.bmiHeader;
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    SetDIBitsToDevice(dc, to.left, to.top, static_cast<DWORD>(width), static_cast<DWORD>(height), 0, 0, 0, static_cast<UINT>(height),
                      pixels.data(), &info, DIB_RGB_COLORS);
}

// A thread of its own, so that a slow window system does not slow the game
// down. It skips pictures that it has no time for.
void paint_pictures() {
    Picture picture;
    for (;;) {
        {
            std::unique_lock lock(shared.mutex);
            shared.changed.wait(lock, [] { return shared.repaint; });
            shared.repaint = false;
            picture = shared.picture;
        }
        const HDC dc = GetDC(handle);
        paint(dc, picture);
        ReleaseDC(handle, dc);
    }
}

void repaint() {
    {
        const std::lock_guard lock(shared.mutex);
        shared.repaint = true;
    }
    shared.changed.notify_one();
}

LRESULT CALLBACK procedure(HWND w, UINT message, WPARAM wide, LPARAM value) {
    switch (message) {
    case WM_DESTROY:
        std::exit(0);
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
        ValidateRect(w, nullptr);
        repaint();
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(value) != HTCLIENT) break;
        SetCursor(nullptr); // the game draws its own
        return TRUE;
    case WM_MOUSEMOVE: {
        const RECT to = target();
        if (to.right > to.left && to.bottom > to.top)
            input::move_mouse(GET_X_LPARAM(value) - to.left, GET_Y_LPARAM(value) - to.top, to.right - to.left, to.bottom - to.top);
        return 0;
    }
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_RBUTTONDOWN: case WM_RBUTTONUP: {
        const bool down = message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN;
        if (down) SetCapture(w);
        else ReleaseCapture();
        input::press_button(message == WM_RBUTTONDOWN || message == WM_RBUTTONUP, down);
        return 0;
    }
    case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_SYSKEYUP:
        if (message == WM_SYSKEYDOWN && wide == VK_F4) break;
        input::press_key(value >> 16 & 0x7f, value >> 24 & 1, !(value >> 31 & 1));
        return 0;
    }
    return DefWindowProcW(w, message, wide, value);
}
}

bool window::open() {
    WNDCLASSW type{};
    type.style = CS_HREDRAW | CS_VREDRAW; // a new size moves the whole picture
    type.lpfnWndProc = procedure;
    type.hInstance = GetModuleHandleW(nullptr);
    type.hCursor = LoadCursor(nullptr, IDC_ARROW);
    type.lpszClassName = L"F1ManagerProfessional";
    RegisterClassW(&type);
    RECT size{0, 0, 960, 720};
    AdjustWindowRect(&size, WS_OVERLAPPEDWINDOW, FALSE);
    handle = CreateWindowW(type.lpszClassName, L"F1 Manager Professional", WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT,
                           CW_USEDEFAULT, size.right - size.left, size.bottom - size.top, nullptr, nullptr, type.hInstance, nullptr);
    if (handle) std::thread(paint_pictures).detach();
    return handle != nullptr;
}

void window::show(const std::uint8_t* pixels, int width, int height) {
    if (!handle) return;
    const std::size_t size = static_cast<std::size_t>((width * 3 + 3) & ~3) * static_cast<std::size_t>(height);
    {
        // Only the game's thread writes the picture, so reading it here needs no lock.
        auto& picture = shared.picture;
        if (picture.width == width && picture.height == height && std::equal(pixels, pixels + size, picture.pixels.begin())) return;
        const std::lock_guard lock(shared.mutex);
        picture.pixels.assign(pixels, pixels + size);
        picture.width = width;
        picture.height = height;
    }
    repaint();
}

void window::handle_events() {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
}
#else
#include "input.hpp"

#include <SDL.h>
#include <xmmintrin.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {
SDL_Window* handle = nullptr;
SDL_Renderer* renderer = nullptr;
SDL_Texture* texture = nullptr;
int texture_width = 0, texture_height = 0;

// SDL and the graphics driver may use the floating-point unit, whose stack and
// settings belong to the converted code that this interrupts.
class KeepFloatingPoint {
public:
    KeepFloatingPoint() {
        __asm__ volatile("fxsave64 %0; fninit" : "=m"(state_));
        _mm_setcsr(0x1f80);
    }
    ~KeepFloatingPoint() { __asm__ volatile("fxrstor64 %0" : : "m"(state_)); }
    KeepFloatingPoint(const KeepFloatingPoint&) = delete;
    KeepFloatingPoint& operator=(const KeepFloatingPoint&) = delete;

private:
    alignas(16) unsigned char state_[512];
};

// The picture keeps the 4:3 shape of the monitors of the time.
SDL_Rect target(int window_width, int window_height) {
    const int width = std::min(window_width, window_height * 4 / 3), height = width * 3 / 4;
    return {(window_width - width) / 2, (window_height - height) / 2, width, height};
}

void paint() {
    int width = 0, height = 0;
    SDL_GetRendererOutputSize(renderer, &width, &height);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    if (texture) {
        const auto to = target(width, height);
        SDL_RenderCopyEx(renderer, texture, nullptr, &to, 0, nullptr, SDL_FLIP_VERTICAL);
    }
    SDL_RenderPresent(renderer);
}

struct Key {
    std::uint8_t code; // as a PC keyboard sends it
    bool extended;
};

Key pc_key(SDL_Scancode code) {
    // SDL orders these keys by the letter or digit on them.
    static constexpr std::uint8_t letters[] = {0x1e, 0x30, 0x2e, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32,
                                               0x31, 0x18, 0x19, 0x10, 0x13, 0x1f, 0x14, 0x16, 0x2f, 0x11, 0x2d, 0x15, 0x2c};
    static constexpr std::uint8_t keypad[] = {0x4f, 0x50, 0x51, 0x4b, 0x4c, 0x4d, 0x47, 0x48, 0x49, 0x52, 0x53};
    const auto from = [&](SDL_Scancode first) { return static_cast<std::uint8_t>(code - first); };
    if (code >= SDL_SCANCODE_A && code <= SDL_SCANCODE_Z) return {letters[from(SDL_SCANCODE_A)], false};
    if (code >= SDL_SCANCODE_1 && code <= SDL_SCANCODE_0) return {static_cast<std::uint8_t>(0x02 + from(SDL_SCANCODE_1)), false};
    if (code >= SDL_SCANCODE_F1 && code <= SDL_SCANCODE_F10) return {static_cast<std::uint8_t>(0x3b + from(SDL_SCANCODE_F1)), false};
    if (code >= SDL_SCANCODE_KP_1 && code <= SDL_SCANCODE_KP_PERIOD) return {keypad[from(SDL_SCANCODE_KP_1)], false};
    switch (code) {
    case SDL_SCANCODE_ESCAPE: return {0x01, false};
    case SDL_SCANCODE_MINUS: return {0x0c, false};
    case SDL_SCANCODE_EQUALS: return {0x0d, false};
    case SDL_SCANCODE_BACKSPACE: return {0x0e, false};
    case SDL_SCANCODE_TAB: return {0x0f, false};
    case SDL_SCANCODE_LEFTBRACKET: return {0x1a, false};
    case SDL_SCANCODE_RIGHTBRACKET: return {0x1b, false};
    case SDL_SCANCODE_RETURN: return {0x1c, false};
    case SDL_SCANCODE_LCTRL: return {0x1d, false};
    case SDL_SCANCODE_SEMICOLON: return {0x27, false};
    case SDL_SCANCODE_APOSTROPHE: return {0x28, false};
    case SDL_SCANCODE_GRAVE: return {0x29, false};
    case SDL_SCANCODE_LSHIFT: return {0x2a, false};
    case SDL_SCANCODE_BACKSLASH: case SDL_SCANCODE_NONUSHASH: return {0x2b, false};
    case SDL_SCANCODE_COMMA: return {0x33, false};
    case SDL_SCANCODE_PERIOD: return {0x34, false};
    case SDL_SCANCODE_SLASH: return {0x35, false};
    case SDL_SCANCODE_RSHIFT: return {0x36, false};
    case SDL_SCANCODE_KP_MULTIPLY: return {0x37, false};
    case SDL_SCANCODE_LALT: return {0x38, false};
    case SDL_SCANCODE_SPACE: return {0x39, false};
    case SDL_SCANCODE_CAPSLOCK: return {0x3a, false};
    case SDL_SCANCODE_NUMLOCKCLEAR: return {0x45, false};
    case SDL_SCANCODE_SCROLLLOCK: return {0x46, false};
    case SDL_SCANCODE_KP_MINUS: return {0x4a, false};
    case SDL_SCANCODE_KP_PLUS: return {0x4e, false};
    case SDL_SCANCODE_NONUSBACKSLASH: return {0x56, false};
    case SDL_SCANCODE_F11: return {0x57, false};
    case SDL_SCANCODE_F12: return {0x58, false};
    case SDL_SCANCODE_KP_ENTER: return {0x1c, true};
    case SDL_SCANCODE_RCTRL: return {0x1d, true};
    case SDL_SCANCODE_KP_DIVIDE: return {0x35, true};
    case SDL_SCANCODE_RALT: return {0x38, true};
    case SDL_SCANCODE_HOME: return {0x47, true};
    case SDL_SCANCODE_UP: return {0x48, true};
    case SDL_SCANCODE_PAGEUP: return {0x49, true};
    case SDL_SCANCODE_LEFT: return {0x4b, true};
    case SDL_SCANCODE_RIGHT: return {0x4d, true};
    case SDL_SCANCODE_END: return {0x4f, true};
    case SDL_SCANCODE_DOWN: return {0x50, true};
    case SDL_SCANCODE_PAGEDOWN: return {0x51, true};
    case SDL_SCANCODE_INSERT: return {0x52, true};
    case SDL_SCANCODE_DELETE: return {0x53, true};
    default: return {0, false};
    }
}

void move_mouse(int x, int y) {
    int width = 0, height = 0;
    SDL_GetWindowSize(handle, &width, &height);
    const auto to = target(width, height);
    if (to.w > 0 && to.h > 0) input::move_mouse(x - to.x, y - to.y, to.w, to.h);
}
}

bool window::open() {
    const KeepFloatingPoint keep;
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
    if (SDL_Init(SDL_INIT_VIDEO) == 0) {
        // Without a desktop, SDL falls back to drivers that show nothing.
        const std::string driver = SDL_GetCurrentVideoDriver();
        if (driver == "offscreen" || driver == "dummy") {
            std::fprintf(stderr, "Cannot open a window: no desktop found\n");
            return false;
        }
        handle = SDL_CreateWindow("F1 Manager Professional", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 960, 720,
                                  SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
        // Without vertical sync: waiting for the monitor would hold up the game's timer.
        if (handle) renderer = SDL_CreateRenderer(handle, -1, 0);
    }
    if (!renderer) {
        std::fprintf(stderr, "Cannot open a window: %s\n", SDL_GetError());
        return false;
    }
    SDL_StopTextInput();
    SDL_ShowCursor(SDL_DISABLE); // the game draws its own
    paint();
    return true;
}

void window::show(const std::uint8_t* pixels, int width, int height) {
    if (!renderer) return;
    const KeepFloatingPoint keep;
    if (!texture || width != texture_width || height != texture_height) {
        if (texture) SDL_DestroyTexture(texture);
        texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_BGR24, SDL_TEXTUREACCESS_STREAMING, width, height);
        texture_width = width;
        texture_height = height;
    }
    SDL_UpdateTexture(texture, nullptr, pixels, (width * 3 + 3) & ~3);
    paint();
}

void window::handle_events() {
    if (!renderer) return;
    const KeepFloatingPoint keep;
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
        case SDL_QUIT:
            std::exit(0);
        case SDL_WINDOWEVENT:
            if (event.window.event == SDL_WINDOWEVENT_EXPOSED || event.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) paint();
            break;
        case SDL_MOUSEMOTION:
            move_mouse(event.motion.x, event.motion.y);
            break;
        case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
            if (event.button.button != SDL_BUTTON_LEFT && event.button.button != SDL_BUTTON_RIGHT) break;
            move_mouse(event.button.x, event.button.y);
            input::press_button(event.button.button == SDL_BUTTON_RIGHT, event.type == SDL_MOUSEBUTTONDOWN);
            break;
        case SDL_KEYDOWN: case SDL_KEYUP:
            if (const auto key = pc_key(event.key.keysym.scancode); key.code) input::press_key(key.code, key.extended, event.type == SDL_KEYDOWN);
            break;
        }
    }
}
#endif
