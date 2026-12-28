#include "window.hpp"

#ifdef _WIN32
#include "input.hpp"

#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace {
HWND handle = nullptr;
std::vector<std::uint8_t> picture;
int picture_width = 0, picture_height = 0;

// The picture keeps the 4:3 shape of the monitors of the time.
RECT target() {
    RECT client;
    GetClientRect(handle, &client);
    const int width = std::min<int>(client.right, client.bottom * 4 / 3), height = width * 3 / 4;
    const int left = (client.right - width) / 2, top = (client.bottom - height) / 2;
    return {left, top, left + width, top + height};
}

void paint(HDC dc) {
    RECT client;
    GetClientRect(handle, &client);
    const RECT to = target();
    const auto black = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    if (picture.empty()) {
        FillRect(dc, &client, black);
        return;
    }
    const RECT bars[] = {{0, 0, client.right, to.top}, {0, to.bottom, client.right, client.bottom},
                         {0, to.top, to.left, to.bottom}, {to.right, to.top, client.right, to.bottom}};
    for (const auto& bar : bars) FillRect(dc, &bar, black);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof info.bmiHeader;
    info.bmiHeader.biWidth = picture_width;
    info.bmiHeader.biHeight = picture_height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 24;
    SetStretchBltMode(dc, HALFTONE);
    SetBrushOrgEx(dc, 0, 0, nullptr);
    StretchDIBits(dc, to.left, to.top, to.right - to.left, to.bottom - to.top, 0, 0, picture_width, picture_height,
                  picture.data(), &info, DIB_RGB_COLORS, SRCCOPY);
}

LRESULT CALLBACK procedure(HWND w, UINT message, WPARAM wide, LPARAM value) {
    switch (message) {
    case WM_DESTROY:
        std::exit(0);
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint_area;
        paint(BeginPaint(w, &paint_area));
        EndPaint(w, &paint_area);
        return 0;
    }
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
    type.lpfnWndProc = procedure;
    type.hInstance = GetModuleHandleW(nullptr);
    type.hCursor = LoadCursor(nullptr, IDC_ARROW);
    type.lpszClassName = L"F1ManagerProfessional";
    RegisterClassW(&type);
    RECT size{0, 0, 960, 720};
    AdjustWindowRect(&size, WS_OVERLAPPEDWINDOW, FALSE);
    handle = CreateWindowW(type.lpszClassName, L"F1 Manager Professional", WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT,
                           CW_USEDEFAULT, size.right - size.left, size.bottom - size.top, nullptr, nullptr, type.hInstance, nullptr);
    return handle != nullptr;
}

void window::show(const std::uint8_t* pixels, int width, int height) {
    if (!handle) return;
    picture.assign(pixels, pixels + ((width * 3 + 3) & ~3) * height);
    picture_width = width;
    picture_height = height;
    const HDC dc = GetDC(handle);
    paint(dc);
    ReleaseDC(handle, dc);
}

void window::handle_events() {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
}
#else
bool window::open() { return false; }
void window::show(const std::uint8_t*, int, int) {}
void window::handle_events() {}
#endif
