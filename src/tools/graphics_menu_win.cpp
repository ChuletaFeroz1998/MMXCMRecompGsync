#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "graphics_menu.h"
#include <algorithm>

namespace {
struct WindowsCanvas : GraphicsCanvas {
    HDC dc;
    int width, height;
    WindowsCanvas(HDC dc, int w, int h) : dc(dc), width(w), height(h) {}
    RECT rect(int x, int top, int w, int h) const {
        return {MulDiv(x, width, 480), MulDiv(top, height, 360),
                MulDiv(x + w, width, 480), MulDiv(top + h, height, 360)};
    }
    void fill(int x, int top, int w, int h, uint32_t color) override {
        auto area = rect(x, top, w, h);
        SetDCBrushColor(dc, RGB(color >> 16, color >> 8, color));
        FillRect(dc, &area, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }
    void label(const std::string& text, int x, int top, int w, int size, bool right) override {
        int count = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
        std::wstring value(count, L' ');
        MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), value.data(), count);
        HFONT font = CreateFontW(-MulDiv(size, height, 360), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        auto old = SelectObject(dc, font);
        auto area = rect(x, top, w, size * 3 / 2);
        DrawTextW(dc, value.data(), count, &area, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | (right ? DT_RIGHT : DT_LEFT));
        SelectObject(dc, old);
        DeleteObject(font);
    }
};
}

bool rasterize_graphics_menu(const GraphicsMenu& menu, int width, int height, std::vector<uint8_t>& pixels) {
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB};
    HDC dc = CreateCompatibleDC(nullptr);
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dc || !bitmap) { DeleteObject(bitmap); DeleteDC(dc); return false; }
    auto old = SelectObject(dc, bitmap);
    const size_t count = size_t(width) * height;
    auto dib = static_cast<uint32_t*>(bits);
    constexpr uint32_t transparent = 0x00ff00ff;
    std::fill_n(dib, count, transparent);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    WindowsCanvas canvas(dc, width, height);
    draw_graphics_menu(menu, canvas);
    GdiFlush();
    pixels.resize(count * 4);
    for (size_t i = 0; i < count; ++i) {
        const auto rgb = dib[i] & 0xffffff;
        if (rgb == transparent) continue;
        pixels[4*i] = uint8_t(rgb >> 16);
        pixels[4*i+1] = uint8_t(rgb >> 8);
        pixels[4*i+2] = uint8_t(rgb);
        pixels[4*i+3] = 255;
    }
    SelectObject(dc, old);
    DeleteObject(bitmap);
    DeleteDC(dc);
    return true;
}
