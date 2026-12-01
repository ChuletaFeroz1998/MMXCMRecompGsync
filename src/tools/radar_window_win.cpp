#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <SDL3/SDL.h>
#include "radar.h"
#include "radar_window.h"
#include "rt.h"
#include <array>

namespace {
HWND panel = nullptr;
uint32_t keys = 0;
std::array<uint32_t, TreasureRadar::width * TreasureRadar::height> lcd;

LRESULT CALLBACK radar_proc(HWND hwnd, UINT msg, WPARAM key, LPARAM arg) {
    switch (msg) {
    case WM_TIMER:
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_KILLFOCUS:
        keys = 0;
        read_radar_lcd(lcd, 0);
        return 0;
    case WM_KEYDOWN: case WM_KEYUP: {
        uint32_t mask = key == 'A' ? 1 : key == 'B' ? 2 : key == 'R' ? 0x100 : key == 'L' ? 0x200 : 0;
        if (msg == WM_KEYDOWN) keys |= mask; else keys &= ~mask;
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        RECT r;
        GetClientRect(hwnd, &r);
        read_radar_lcd(lcd, keys);
        for (auto& c : lcd) c = ((c & 255) << 16) | (c & 0xff00) | ((c >> 16) & 255);
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), TreasureRadar::width, -int(TreasureRadar::height), 1, 32, BI_RGB};
        StretchDIBits(dc, 0, 0, r.right, r.bottom, 0, 0, TreasureRadar::width, TreasureRadar::height,
                      lcd.data(), &info, DIB_RGB_COLORS, SRCCOPY);
        EndPaint(hwnd, &paint);
        return 0;
    }
    case WM_CLOSE:
        KillTimer(hwnd, 1);
        ShowWindow(hwnd, SW_HIDE);
        keys = 0;
        read_radar_lcd(lcd, 0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, key, arg);
}

bool SDLCALL shortcuts(void*, SDL_Event* event) {
    if (event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat && event->key.scancode == SDL_SCANCODE_R &&
        (event->key.mod & SDL_KMOD_CTRL) && (event->key.mod & SDL_KMOD_SHIFT)) show_radar_window();
    return true;
}
}

void show_radar_window() {
    if (!SDL_RunOnMainThread([](void*) {
        if (!panel) {
            WNDCLASSW wc{};
            wc.lpfnWndProc = radar_proc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
            wc.lpszClassName = L"MMXCMTreasureRadar";
            RegisterClassW(&wc);
            RECT r{0, 0, 2*TreasureRadar::width, 2*TreasureRadar::height};
            AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
            panel = CreateWindowW(wc.lpszClassName, L"Treasure Radar", WS_OVERLAPPEDWINDOW,
                                  CW_USEDEFAULT, CW_USEDEFAULT, r.right-r.left, r.bottom-r.top,
                                  nullptr, nullptr, wc.hInstance, nullptr);
            if (!panel) { rt_log("Treasure Radar: could not create the LCD window"); return; }
            SDL_AddEventWatch(shortcuts, nullptr);
        }
        ShowWindow(panel, SW_SHOWNOACTIVATE);
        SetTimer(panel, 1, 33, nullptr);
        InvalidateRect(panel, nullptr, FALSE);
    }, nullptr, false)) rt_log("Treasure Radar: %s", SDL_GetError());
}
