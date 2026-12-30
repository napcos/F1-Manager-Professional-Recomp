#include "window.hpp"

#include "gpu.hpp"
#include "input.hpp"
#include "scene.hpp"
#include "sprites.hpp"
#include "track.hpp"
#include "upscale.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <exception>
#include <memory>
#include <string>
#include <vector>

namespace {
std::shared_ptr<Scenery> scenery;
std::filesystem::path scenery_file, own_scenery, shaders_file, enlargers;
// One of these draws. The second is for computers without Vulkan.
std::unique_ptr<Gpu> gpu;
std::unique_ptr<Upscaler> upscaler; // made when first needed; ends before the scenery
window::Vulkan vulkan = window::Vulkan::on;
window::Look look;
bool hidden = false; // the window
bool film = false;   // whether a restored film shows, see show_film
Scenery::Pointer pointer;    // of the mouse
bool buttons_count = true;   // whether presses go to the game

// Above this height the system enlarges the rest of the way.
constexpr int highest_enlarged = 1440;

// Films are not enlarged from few pixels, and have no scenery.
window::Filter filter() { return film && look.filter == window::Filter::hd ? window::Filter::smooth : look.filter; }

// How much of a film shows on each side of the 4:3 picture, which is this wide
// and has this much room on the left. The whole film has the shape of 16:9.
int film_side(int width, int room) { return film && look.shape == window::Shape::wide ? std::clamp(width / 6, 0, std::max(room, 0)) : 0; }

// How much of the scenery fits next to the game's picture, which is this wide
// and has this much room on the left.
int wing(int width, int room) {
    if (!scenery || look.shape != window::Shape::wide || filter() != window::Filter::hd) return 0;
    return std::clamp(width * Scenery::wing / Scenery::game_width, 0, std::max(room, 0));
}

// The mouse at a place in the window, and the game's picture there.
void place_mouse(int x, int y, int left, int top, int width, int height) {
    if (width < 1 || height < 1) return;
    if (gpu) {
        const auto mouse = track::take_mouse(x, y);
        if (!mouse) return;
        x = mouse->x, y = mouse->y;
        if (mouse->in_view) {
            pointer = {x, y, 0, 0};
            buttons_count = true;
            return input::move_mouse(x, y, Scenery::game_width, Scenery::game_height);
        }
    }
    x -= left, y -= top;
    if (!wing(width, left)) {
        pointer = {};
        buttons_count = true;
        return input::move_mouse(x, y, width, height);
    }
    const auto units = [](int at, int size, int count) { return at < 0 ? -1 - (-1 - at) * count / size : at * count / size; };
    const auto spot = scenery->spot(units(x, width, Scenery::game_width), units(y, height, Scenery::game_height));
    pointer = spot.pointer;
    buttons_count = spot.buttons;
    input::move_mouse(pointer.x, pointer.y, Scenery::game_width, Scenery::game_height);
}

// For a window of this size, with the game's picture there.
void arrange(int window_width, int window_height, int left, int top, int width, int height) {
    Gpu::Layout layout;
    layout.window_width = window_width, layout.window_height = window_height;
    layout.left = left, layout.top = top, layout.width = width, layout.height = height;
    layout.wing = wing(width, left), layout.filter = static_cast<int>(filter());
    if (gpu->can_trace()) layout.rays = look.rays;
    if (gpu->enlarger().state == enlarging::State::ready) layout.enlarging = look.enlarging;
    scene::with_world((layout.rays.on || layout.enlarging.on) && layout.filter == 0);
    if (track::update(*gpu, layout))
        if (const auto mouse = track::mouse(); mouse.x > 0 || mouse.y > 0) place_mouse(mouse.x, mouse.y, left, top, width, height);
    gpu->arrange(layout);
}

void open_scenery() {
    try {
        scenery = std::make_shared<Scenery>(scenery_file, own_scenery);
    } catch (const std::exception& e) {
        scenery = nullptr;
        std::fprintf(stderr, "Cannot use %s: %s\n", scenery_file.string().c_str(), e.what());
    }
}

// Starts drawing with Vulkan if that is possible.
bool open_gpu(Gpu::System system) {
    system.shaders = shaders_file;
    system.enlargers = enlargers;
    try {
        gpu = std::make_unique<Gpu>(system, scenery, sprites::art(), vulkan == window::Vulkan::slow);
        std::fprintf(stderr, "Drawing with Vulkan on %s\n", gpu->name().c_str());
        return true;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Drawing without Vulkan: %s\n", e.what());
        return false;
    }
}

// After a failure: once in a while it is worth another attempt, for example
// when the computer was asleep.
bool try_again() {
    using Clock = std::chrono::steady_clock;
    static Clock::time_point last;
    const auto now = Clock::now();
    const bool long_ago = last == Clock::time_point{} || now - last > std::chrono::minutes(1);
    last = now;
    return long_ago;
}

void close_gpu() {
    gpu.reset();
    track::close();
    if (scenery) open_scenery(); // that one was no longer complete
}

void press(bool right, bool down) {
    if (gpu && track::take_button(right, down)) return;
    if (buttons_count || !down) input::press_button(right, down);
}

void enlarge(const std::uint8_t* pixels, int width, int height, int to_width, int to_height, int room, const std::uint8_t* numbers,
             const std::uint8_t* palette) {
    int side = wing(to_width, room);
    if (!upscaler) upscaler = std::make_unique<Upscaler>(sprites::art());
    if (to_height > highest_enlarged) {
        to_width = to_width * highest_enlarged / to_height;
        side = side * highest_enlarged / to_height;
        to_height = highest_enlarged;
    }
    const Upscaler::Indexed indexed{numbers, palette, pointer, sprites::drawn()};
    upscaler->submit(pixels, width, height, to_width, to_height, side, side ? scenery.get() : nullptr, numbers ? &indexed : nullptr);
}

// The part of a film that shows next to a 4:3 picture this wide with this much
// room on the left. Everything when the picture fills the window.
struct Part {
    const std::uint8_t* pixels;
    int width;
};
Part part_of_film(const std::uint8_t* pixels, int width, int height, std::uint64_t number, int picture_width, int room) {
    static std::vector<std::uint8_t> part;
    static std::uint64_t last_number = 0;
    static int last_width = 0;
    if (look.shape == window::Shape::stretched) return {pixels, width};
    const int middle = std::min(height * 4 / 3, width), side = picture_width > 0 ? film_side(picture_width, room) * middle / picture_width : 0;
    const int wanted = std::min((middle + 2 * side) & ~1, width);
    if (wanted == width) return {pixels, width};
    if (number != last_number || wanted != last_width || part.empty()) {
        const auto from_row = static_cast<std::size_t>((width * 3 + 3) & ~3), to_row = static_cast<std::size_t>((wanted * 3 + 3) & ~3);
        part.resize(to_row * static_cast<std::size_t>(height));
        for (std::size_t y = 0; y < static_cast<std::size_t>(height); ++y)
            std::memcpy(&part[y * to_row], pixels + y * from_row + (width - wanted) / 2 * 3, static_cast<std::size_t>(wanted) * 3);
        last_number = number, last_width = wanted;
    }
    return {part.data(), wanted};
}
}

void window::use_scenery(const std::filesystem::path& file, const std::filesystem::path& own) {
    std::error_code error;
    if (!std::filesystem::exists(file, error)) return;
    scenery_file = file;
    own_scenery = own;
    open_scenery();
}
window::View window::view() { return static_cast<View>(track::chosen()); }
bool window::has_scenery() { return scenery != nullptr; }
void window::use_vulkan(Vulkan wanted) { vulkan = wanted; }
void window::keep_shaders(const std::filesystem::path& file) { shaders_file = file; }
std::chrono::milliseconds window::refresh_time() { return std::chrono::milliseconds(gpu ? 7 : 16); }
std::string window::graphics_card() { return gpu ? gpu->name() : ""; }
bool window::can_trace_rays() { return gpu && gpu->can_trace(); }
enlarging::Found window::enlarger() { return gpu ? gpu->enlarger() : enlarging::Found{}; }
void window::use_enlargers(const std::filesystem::path& folder) { enlargers = folder; }

#ifdef _WIN32
#include "menu.hpp"
#include "stretch.hpp"

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>

#define VK_USE_PLATFORM_WIN32_KHR
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>
#include <vulkan/vulkan_win32.h>

#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <mutex>
#include <thread>
#include <vector>

namespace {
HWND handle = nullptr;
bool panel_open = false;

// What the window shows.
struct Picture {
    std::vector<std::uint8_t> pixels; // as the game drew it
    int width = 0, height = 0;
    std::vector<std::uint32_t> enlarged; // used instead when there is one
    int enlarged_width = 0, enlarged_height = 0, wing = 0;
    std::vector<std::uint32_t> panel; // in front
    int panel_width = 0, panel_height = 0;
    window::Look look;
    bool film = false;
};

// What the game's thread hands to the one that paints. Only the game's thread
// writes the picture, so it needs the lock for that alone.
struct Shared {
    std::mutex mutex;
    std::condition_variable changed;
    Picture picture;
    bool repaint = false;
};
Shared& shared = *new Shared; // never destroyed: the painter runs until the program ends
std::vector<std::uint8_t> bright_pixels; // while the panel is open, the originals
std::vector<std::uint32_t> bright_enlarged;
WINDOWPLACEMENT placement{};

// The picture normally keeps the 4:3 shape of the monitors of the time.
RECT target(window::Shape shape, bool of_film = film) {
    RECT client;
    GetClientRect(handle, &client);
    if (shape == window::Shape::stretched) return client;
    const int width = std::min<int>(client.right, client.bottom * 4 / 3), height = width * 3 / 4;
    const int left = (client.right - width) / 2, top = (client.bottom - height) / 2;
    const int side = of_film && shape == window::Shape::wide ? std::min(width / 6, left) : 0;
    return {left - side, top, left + width + side, top + height};
}

void paint(HDC dc, const Picture& picture) {
    static Stretcher stretcher;
    RECT client;
    GetClientRect(handle, &client);
    RECT to = target(picture.look.shape, picture.film);
    if (!picture.enlarged.empty() && picture.wing) {
        const int side = (to.right - to.left) * picture.wing / (picture.enlarged_width - 2 * picture.wing);
        to.left -= side, to.right += side;
    }
    const auto black = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    const int width = to.right - to.left, height = to.bottom - to.top;
    if (picture.pixels.empty() || width <= 0 || height <= 0) {
        FillRect(dc, &client, black);
        return;
    }
    const RECT bars[] = {{0, 0, client.right, to.top}, {0, to.bottom, client.right, client.bottom},
                         {0, to.top, to.left, to.bottom}, {to.right, to.top, client.right, to.bottom}};
    for (const auto& bar : bars) FillRect(dc, &bar, black);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof info.bmiHeader;
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    if (!picture.enlarged.empty() || picture.look.filter == window::Filter::none) {
        const bool small = picture.enlarged.empty();
        info.bmiHeader.biWidth = small ? picture.width : picture.enlarged_width;
        info.bmiHeader.biHeight = small ? picture.height : picture.enlarged_height;
        info.bmiHeader.biBitCount = small ? 24 : 32;
        const void* pixels = small ? static_cast<const void*>(picture.pixels.data()) : picture.enlarged.data();
        if (width == info.bmiHeader.biWidth && height == info.bmiHeader.biHeight) {
            SetDIBitsToDevice(dc, to.left, to.top, static_cast<DWORD>(width), static_cast<DWORD>(height), 0, 0, 0, static_cast<UINT>(height), pixels,
                              &info, DIB_RGB_COLORS);
            return;
        }
        SetStretchBltMode(dc, small ? COLORONCOLOR : HALFTONE);
        SetBrushOrgEx(dc, 0, 0, nullptr);
        StretchDIBits(dc, to.left, to.top, width, height, 0, 0, info.bmiHeader.biWidth, info.bmiHeader.biHeight, pixels, &info, DIB_RGB_COLORS, SRCCOPY);
        return;
    }
    const auto& pixels = stretcher.run(picture.pixels.data(), picture.width, picture.height, width, height);
    SetDIBitsToDevice(dc, to.left, to.top, static_cast<DWORD>(width), static_cast<DWORD>(height), 0, 0, 0, static_cast<UINT>(height),
                      pixels.data(), &info, DIB_RGB_COLORS);
}

void paint_panel(HDC dc, const Picture& picture) {
    const auto& panel = picture.panel;
    const int panel_width = picture.panel_width, panel_height = picture.panel_height;
    if (panel.empty()) return;
    RECT client;
    GetClientRect(handle, &client);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof info.bmiHeader;
    info.bmiHeader.biWidth = panel_width;
    info.bmiHeader.biHeight = -panel_height; // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    SetDIBitsToDevice(dc, (client.right - panel_width) / 2, (client.bottom - panel_height) / 2, static_cast<DWORD>(panel_width),
                      static_cast<DWORD>(panel_height), 0, 0, 0, static_cast<UINT>(panel_height), panel.data(), &info, DIB_RGB_COLORS);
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
        paint_panel(dc, picture);
        ReleaseDC(handle, dc);
    }
}

// Tells Vulkan the size of the window and where the picture goes.
void arrange() {
    RECT client;
    GetClientRect(handle, &client);
    const RECT to = target(look.shape);
    arrange(client.right, client.bottom, to.left, to.top, to.right - to.left, to.bottom - to.top);
}

bool try_vulkan() {
    if (vulkan == window::Vulkan::off) return false;
    const HMODULE library = LoadLibraryExW(L"vulkan-1.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    const auto get = library ? reinterpret_cast<PFN_vkGetInstanceProcAddr>(reinterpret_cast<void*>(GetProcAddress(library, "vkGetInstanceProcAddr"))) : nullptr;
    if (!get) {
        std::fprintf(stderr, "Drawing without Vulkan: it is not installed\n");
        return false;
    }
    const auto surface = [get](void* instance) {
        VkWin32SurfaceCreateInfoKHR info{};
        info.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
        info.hinstance = GetModuleHandleW(nullptr);
        info.hwnd = handle;
        const auto create = reinterpret_cast<PFN_vkCreateWin32SurfaceKHR>(get(static_cast<VkInstance>(instance), "vkCreateWin32SurfaceKHR"));
        VkSurfaceKHR made = VK_NULL_HANDLE;
        if (!create || create(static_cast<VkInstance>(instance), &info, nullptr, &made) != VK_SUCCESS) return std::uint64_t{0};
        return reinterpret_cast<std::uint64_t>(made);
    };
    if (!open_gpu({reinterpret_cast<void*>(get), {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME}, surface, {}, {}})) return false;
    arrange();
    return true;
}

void repaint() {
    if (gpu) {
        arrange();
        return gpu->repaint();
    }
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
        SetCursor(panel_open || track::cursor() ? LoadCursor(nullptr, IDC_ARROW) : nullptr); // the game draws its own
        return TRUE;
    case WM_MOUSEMOVE: {
        if (menu::take_mouse(GET_X_LPARAM(value), GET_Y_LPARAM(value))) return 0;
        const RECT to = target(look.shape);
        place_mouse(GET_X_LPARAM(value), GET_Y_LPARAM(value), to.left, to.top, to.right - to.left, to.bottom - to.top);
        return 0;
    }
    case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_RBUTTONDOWN: case WM_RBUTTONUP: {
        const bool down = message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN;
        if (down) SetCapture(w);
        else ReleaseCapture();
        const bool right = message == WM_RBUTTONDOWN || message == WM_RBUTTONUP;
        if (!menu::take_button(right, down, GET_X_LPARAM(value), GET_Y_LPARAM(value))) press(right, down);
        return 0;
    }
    case WM_KEYDOWN: case WM_KEYUP: case WM_SYSKEYDOWN: case WM_SYSKEYUP: {
        if (message == WM_SYSKEYDOWN && wide == VK_F4) break;
        const unsigned scan_code = value >> 16 & 0x7f;
        const bool extended = value >> 24 & 1, down = !(value >> 31 & 1);
        if (!menu::take_key(scan_code, extended, down) && !track::take_key(scan_code, extended, down)) input::press_key(scan_code, extended, down);
        return 0;
    }
    }
    return DefWindowProcW(w, message, wide, value);
}

bool make_window() {
    SetProcessDPIAware(); // or Windows enlarges the finished picture and blurs it
    WNDCLASSW type{};
    type.style = CS_HREDRAW | CS_VREDRAW; // a new size moves the whole picture
    type.lpfnWndProc = procedure;
    type.hInstance = GetModuleHandleW(nullptr);
    type.hCursor = LoadCursor(nullptr, IDC_ARROW);
    type.lpszClassName = L"F1ManagerProfessional";
    RegisterClassW(&type);
    RECT size{0, 0, look.size.width, look.size.height};
    AdjustWindowRect(&size, WS_OVERLAPPEDWINDOW, FALSE);
    handle = CreateWindowW(type.lpszClassName, L"F1 Manager Professional (F10: menu)", WS_OVERLAPPEDWINDOW | (hidden ? 0 : WS_VISIBLE), CW_USEDEFAULT,
                           CW_USEDEFAULT, size.right - size.left, size.bottom - size.top, nullptr, nullptr, type.hInstance, nullptr);
    return handle != nullptr;
}
}

bool window::open() {
    if (!make_window()) return false;
    if (!try_vulkan()) std::thread(paint_pictures).detach();
    return true;
}

bool window::prepare_shaders() {
    hidden = true;
    const bool done = make_window() && try_vulkan();
    gpu.reset();
    return done;
}

void window::change(const Look& wanted) {
    if (!handle) return;
    const bool was_fullscreen = look.fullscreen;
    look = wanted;
    track::choose(static_cast<track::Size>(look.view));
    if (look.filter != Filter::hd) upscaler.reset();
    {
        const std::lock_guard lock(shared.mutex);
        shared.picture.look = look;
        if (look.filter != Filter::hd) {
            shared.picture.enlarged.clear();
            bright_enlarged.clear();
        }
    }
    const HWND over = HWND_TOP;
    if (look.fullscreen) {
        if (was_fullscreen) {
            repaint();
            return;
        }
        placement.length = sizeof placement;
        GetWindowPlacement(handle, &placement);
        MONITORINFO info{};
        info.cbSize = sizeof info;
        GetMonitorInfoW(MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &info);
        const RECT& all = info.rcMonitor;
        SetWindowLongPtrW(handle, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowPos(handle, over, all.left, all.top, all.right - all.left, all.bottom - all.top, SWP_FRAMECHANGED);
        return;
    }
    SetWindowLongPtrW(handle, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);
    if (was_fullscreen) SetWindowPlacement(handle, &placement);
    if (IsZoomed(handle)) ShowWindow(handle, SW_RESTORE);
    RECT size{0, 0, look.size.width, look.size.height};
    AdjustWindowRect(&size, WS_OVERLAPPEDWINDOW, FALSE);
    const int width = size.right - size.left, height = size.bottom - size.top;
    MONITORINFO info{};
    info.cbSize = sizeof info;
    GetMonitorInfoW(MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &info);
    const RECT& free = info.rcWork;
    SetWindowPos(handle, over, std::max(free.left, (free.left + free.right - width) / 2), std::max(free.top, (free.top + free.bottom - height) / 2),
                 width, height, SWP_FRAMECHANGED);
    repaint();
}

window::Size window::size() {
    RECT client{};
    if (handle) GetClientRect(handle, &client);
    return {client.right, client.bottom};
}

window::Size window::monitor() {
    MONITORINFO info{};
    info.cbSize = sizeof info;
    if (!handle || !GetMonitorInfoW(MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &info)) return {0, 0};
    return {info.rcMonitor.right - info.rcMonitor.left, info.rcMonitor.bottom - info.rcMonitor.top};
}

void window::show_panel(const std::uint32_t* pixels, int width, int height) {
    if (!handle) return;
    panel_open = pixels != nullptr;
    if (gpu) {
        gpu->show_panel(pixels, width, height);
    } else {
        const std::lock_guard lock(shared.mutex);
        auto& picture = shared.picture;
        if (pixels && picture.panel.empty()) {
            bright_pixels = picture.pixels;
            bright_enlarged = picture.enlarged;
            for (auto& value : picture.pixels) value /= 3;
            for (auto& value : picture.enlarged) value = (value >> 2 & 0x3f3f3f) + (value >> 4 & 0x0f0f0f);
        } else if (!pixels && !picture.panel.empty()) {
            picture.pixels.swap(bright_pixels);
            picture.enlarged.swap(bright_enlarged);
        }
        if (pixels) picture.panel.assign(pixels, pixels + static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
        else picture.panel.clear();
        picture.panel_width = width;
        picture.panel_height = height;
    }
    SetCursor(panel_open ? LoadCursor(nullptr, IDC_ARROW) : nullptr);
    repaint();
}

static void show_picture(const std::uint8_t* pixels, int width, int height, const std::uint8_t* numbers, const std::uint8_t* palette) {
    if (!handle) return;
    if (gpu && gpu->failed()) {
        close_gpu();
        if (!try_again() || !try_vulkan()) std::thread(paint_pictures).detach();
    }
    if (gpu) {
        arrange();
        static bool cursor = false;
        if (cursor != track::cursor() && !panel_open) {
            cursor = !cursor;
            POINT at;
            if (GetCursorPos(&at) && WindowFromPoint(at) == handle) SetCursor(cursor ? LoadCursor(nullptr, IDC_ARROW) : nullptr);
        }
        return gpu->show(pixels, width, height, numbers, palette, pointer, sprites::drawn());
    }
    const std::size_t size = static_cast<std::size_t>((width * 3 + 3) & ~3) * static_cast<std::size_t>(height);
    auto& picture = shared.picture;
    bool changed = false;
    if (picture.film != film || (film && !picture.enlarged.empty())) {
        const std::lock_guard lock(shared.mutex);
        picture.film = film;
        if (film) picture.enlarged.clear();
        changed = true;
    }
    if (picture.width != width || picture.height != height || picture.pixels.size() != size || !std::equal(pixels, pixels + size, picture.pixels.begin())) {
        const std::lock_guard lock(shared.mutex);
        picture.pixels.assign(pixels, pixels + size);
        picture.width = width;
        picture.height = height;
        changed = true;
    }
    if (filter() == window::Filter::hd) {
        // Finished pictures come later, and also change with the mouse.
        const RECT to = target(look.shape);
        enlarge(pixels, width, height, to.right - to.left, to.bottom - to.top, to.left, numbers, palette);
        changed = upscaler->collect([&picture](const Upscaler::Result& r) {
            const std::lock_guard lock(shared.mutex);
            const auto row = static_cast<std::size_t>(r.width);
            const bool all = picture.enlarged_width != r.width || picture.enlarged_height != r.height || picture.enlarged.empty();
            picture.enlarged.resize(row * static_cast<std::size_t>(r.height));
            picture.enlarged_width = r.width, picture.enlarged_height = r.height, picture.wing = r.wing;
            const auto first = all ? 0 : row * static_cast<std::size_t>(r.first_row);
            const auto last = row * static_cast<std::size_t>(all ? r.height : r.last_row);
            std::copy(r.pixels + first, r.pixels + last, picture.enlarged.begin() + static_cast<std::ptrdiff_t>(first));
        });
    }
    if (changed) repaint();
}

void window::handle_events() {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
}
#else
#include "menu.hpp"

#include <SDL.h>
#include <SDL_vulkan.h>
#include <xmmintrin.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {
SDL_Window* handle = nullptr;
SDL_Renderer* renderer = nullptr;
SDL_Texture* texture = nullptr;
SDL_Texture* panel = nullptr;
int texture_width = 0, texture_height = 0;
int texture_wing = 0;
Uint32 texture_format = 0;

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

// The picture normally keeps the 4:3 shape of the monitors of the time.
SDL_Rect target(int window_width, int window_height) {
    if (look.shape == window::Shape::stretched) return {0, 0, window_width, window_height};
    const int width = std::min(window_width, window_height * 4 / 3), height = width * 3 / 4;
    const int left = (window_width - width) / 2, side = film_side(width, left);
    return {left - side, (window_height - height) / 2, width + 2 * side, height};
}

// In pixels, of which there can be more than SDL's units for the window.
window::Size drawable() {
    window::Size size{0, 0};
    if (gpu) SDL_Vulkan_GetDrawableSize(handle, &size.width, &size.height);
    else if (renderer) SDL_GetRendererOutputSize(renderer, &size.width, &size.height);
    return size;
}

bool usable() { return gpu || renderer; }

void paint() {
    const auto [width, height] = drawable();
    if (gpu) {
        const auto to = target(width, height);
        arrange(width, height, to.x, to.y, to.w, to.h);
        return gpu->repaint();
    }
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    if (texture) {
        auto to = target(width, height);
        if (texture_wing) {
            const int side = to.w * texture_wing / (texture_width - 2 * texture_wing);
            to.x -= side, to.w += 2 * side;
        }
        const Uint8 light = panel ? 85 : 255;
        SDL_SetTextureColorMod(texture, light, light, light);
        SDL_SetTextureScaleMode(texture, look.filter == window::Filter::none ? SDL_ScaleModeNearest : SDL_ScaleModeLinear);
        SDL_RenderCopyEx(renderer, texture, nullptr, &to, 0, nullptr, SDL_FLIP_VERTICAL);
    }
    if (panel) {
        SDL_Rect to{};
        SDL_QueryTexture(panel, nullptr, nullptr, &to.w, &to.h);
        to.x = (width - to.w) / 2;
        to.y = (height - to.h) / 2;
        SDL_RenderCopy(renderer, panel, nullptr, &to);
    }
    SDL_RenderPresent(renderer);
}

void need_texture(int width, int height, Uint32 format) {
    if (texture && width == texture_width && height == texture_height && format == texture_format) return;
    if (texture) SDL_DestroyTexture(texture);
    texture = SDL_CreateTexture(renderer, format, SDL_TEXTUREACCESS_STREAMING, width, height);
    texture_width = width;
    texture_height = height;
    texture_format = format;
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

// SDL gives the mouse in units of the desktop, which can be larger than pixels.
SDL_Point in_pixels(int x, int y) {
    int width = 0, height = 0;
    SDL_GetWindowSize(handle, &width, &height);
    const auto [wide, high] = drawable();
    return {x * wide / std::max(width, 1), y * high / std::max(height, 1)};
}

void move_mouse(int x, int y) {
    const auto [width, height] = drawable();
    const auto at = in_pixels(x, y);
    const auto to = target(width, height);
    place_mouse(at.x, at.y, to.x, to.y, to.w, to.h);
}

bool make_window(Uint32 more) {
    handle = SDL_CreateWindow("F1 Manager Professional (F10: menu)", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, look.size.width, look.size.height,
                              SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (look.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0) | (hidden ? SDL_WINDOW_HIDDEN : 0) | more);
    return handle != nullptr;
}

// A window made for Vulkan is of no use without it, and the other way round.
bool try_vulkan() {
    if (vulkan == window::Vulkan::off) return false;
    if (!make_window(SDL_WINDOW_VULKAN)) {
        std::fprintf(stderr, "Drawing without Vulkan: %s\n", SDL_GetError());
        return false;
    }
    unsigned count = 0;
    SDL_Vulkan_GetInstanceExtensions(handle, &count, nullptr);
    std::vector<const char*> names(count);
    SDL_Vulkan_GetInstanceExtensions(handle, &count, names.data());
    const auto surface = [](void* instance) {
        VkSurfaceKHR made{};
        if (!SDL_Vulkan_CreateSurface(handle, static_cast<VkInstance>(instance), &made)) return std::uint64_t{0};
        return reinterpret_cast<std::uint64_t>(made);
    };
    if (open_gpu({SDL_Vulkan_GetVkGetInstanceProcAddr(), {names.begin(), names.end()}, surface, {}, {}})) return true;
    SDL_DestroyWindow(handle);
    handle = nullptr;
    return false;
}

bool open_renderer() {
    // Without vertical sync: waiting for the monitor would hold up the game's timer.
    if (make_window(0)) renderer = SDL_CreateRenderer(handle, -1, 0);
    if (!renderer) std::fprintf(stderr, "Cannot open a window: %s\n", SDL_GetError());
    return renderer != nullptr;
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
        if (!try_vulkan() && !open_renderer()) return false;
    } else {
        std::fprintf(stderr, "Cannot open a window: %s\n", SDL_GetError());
        return false;
    }
    SDL_StopTextInput();
    SDL_ShowCursor(SDL_DISABLE); // the game draws its own
    paint();
    return true;
}

bool window::prepare_shaders() {
    hidden = true;
    const bool done = SDL_Init(SDL_INIT_VIDEO) == 0 && try_vulkan();
    gpu.reset();
    SDL_Quit();
    return done;
}

void window::change(const Look& wanted) {
    if (!usable()) return;
    const KeepFloatingPoint keep;
    const bool was_fullscreen = look.fullscreen;
    look = wanted;
    track::choose(static_cast<track::Size>(look.view));
    if (look.filter != Filter::hd) upscaler.reset();
    if (look.fullscreen != was_fullscreen) SDL_SetWindowFullscreen(handle, look.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    if (!look.fullscreen) {
        if (SDL_GetWindowFlags(handle) & SDL_WINDOW_MAXIMIZED) SDL_RestoreWindow(handle);
        int width = 0, height = 0;
        SDL_GetWindowSize(handle, &width, &height);
        const auto [wide, high] = drawable();
        SDL_SetWindowSize(handle, look.size.width * width / std::max(wide, 1), look.size.height * height / std::max(high, 1));
        SDL_SetWindowPosition(handle, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    }
    paint();
}

window::Size window::size() {
    const KeepFloatingPoint keep;
    return drawable();
}

window::Size window::monitor() {
    const KeepFloatingPoint keep;
    SDL_DisplayMode mode{};
    if (!usable() || SDL_GetDesktopDisplayMode(std::max(SDL_GetWindowDisplayIndex(handle), 0), &mode) != 0) return {0, 0};
    // Whether this is in pixels depends on the desktop. Offering a size too many is better than one too few.
    const auto scaled = in_pixels(mode.w, mode.h);
    return {std::max(mode.w, scaled.x), std::max(mode.h, scaled.y)};
}

void window::show_panel(const std::uint32_t* pixels, int width, int height) {
    if (!usable()) return;
    const KeepFloatingPoint keep;
    if (gpu) gpu->show_panel(pixels, width, height);
    if (panel) SDL_DestroyTexture(panel);
    panel = nullptr;
    if (pixels && !gpu) {
        panel = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, width, height);
        if (panel) SDL_UpdateTexture(panel, nullptr, pixels, width * 4);
    }
    SDL_ShowCursor(pixels || track::cursor() ? SDL_ENABLE : SDL_DISABLE);
    paint();
}

static void show_picture(const std::uint8_t* pixels, int width, int height, const std::uint8_t* numbers, const std::uint8_t* palette) {
    if (!usable()) return;
    const KeepFloatingPoint keep;
    if (gpu && gpu->failed()) {
        close_gpu();
        SDL_DestroyWindow(handle);
        handle = nullptr;
        if ((!try_again() || !try_vulkan()) && !open_renderer()) std::exit(1);
        paint();
    }
    if (gpu) {
        const auto [wide, high] = drawable();
        const auto to = target(wide, high);
        arrange(wide, high, to.x, to.y, to.w, to.h);
        static bool cursor = false;
        if (cursor != track::cursor()) cursor = !cursor, SDL_ShowCursor(cursor ? SDL_ENABLE : SDL_DISABLE);
        return gpu->show(pixels, width, height, numbers, palette, pointer, sprites::drawn());
    }
    if (filter() == window::Filter::hd) {
        int wide = 0, high = 0;
        SDL_GetRendererOutputSize(renderer, &wide, &high);
        const auto to = target(wide, high);
        enlarge(pixels, width, height, to.w, to.h, to.x, numbers, palette);
        const bool any = upscaler->collect([](const Upscaler::Result& r) {
            const bool all = !texture || texture_width != r.width || texture_height != r.height || texture_format != SDL_PIXELFORMAT_RGB888;
            need_texture(r.width, r.height, SDL_PIXELFORMAT_RGB888);
            texture_wing = r.wing;
            const SDL_Rect rows{0, all ? 0 : r.first_row, r.width, all ? r.height : r.last_row - r.first_row};
            SDL_UpdateTexture(texture, &rows, r.pixels + static_cast<std::ptrdiff_t>(rows.y) * r.width, r.width * 4);
        });
        if (any) paint();
        return;
    }
    need_texture(width, height, SDL_PIXELFORMAT_BGR24);
    texture_wing = 0;
    SDL_UpdateTexture(texture, nullptr, pixels, (width * 3 + 3) & ~3);
    paint();
}

void window::handle_events() {
    if (!usable()) return;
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
            if (const auto at = in_pixels(event.motion.x, event.motion.y); !menu::take_mouse(at.x, at.y)) move_mouse(event.motion.x, event.motion.y);
            break;
        case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
            if (event.button.button != SDL_BUTTON_LEFT && event.button.button != SDL_BUTTON_RIGHT) break;
            {
                const bool right = event.button.button == SDL_BUTTON_RIGHT, down = event.type == SDL_MOUSEBUTTONDOWN;
                const auto at = in_pixels(event.button.x, event.button.y);
                if (menu::take_button(right, down, at.x, at.y)) break;
                move_mouse(event.button.x, event.button.y);
                press(right, down);
            }
            break;
        case SDL_KEYDOWN: case SDL_KEYUP:
            if (const auto key = pc_key(event.key.keysym.scancode); key.code) {
                const bool down = event.type == SDL_KEYDOWN;
                if (!menu::take_key(key.code, key.extended, down) && !track::take_key(key.code, key.extended, down)) input::press_key(key.code, key.extended, down);
            }
            break;
        }
    }
}
#endif

void window::show(const std::uint8_t* pixels, int width, int height, const std::uint8_t* numbers, const std::uint8_t* palette) {
    film = false;
    show_picture(pixels, width, height, numbers, palette);
}

void window::show_film(const std::uint8_t* pixels, int width, int height, std::uint64_t number) {
    film = true;
    const auto all = size();
    const int picture = std::min(all.width, all.height * 4 / 3);
    const auto part = part_of_film(pixels, width, height, number, picture, (all.width - picture) / 2);
    show_picture(part.pixels, part.width, height, nullptr, nullptr);
}
