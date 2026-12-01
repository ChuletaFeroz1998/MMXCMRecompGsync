#include "control_prompts.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>

namespace controls {
namespace {
float segment(float x, float y, float ax, float ay, float bx, float by) {
    const float dx = bx - ax, dy = by - ay;
    const float t = std::clamp(((x-ax)*dx + (y-ay)*dy) / (dx*dx + dy*dy), 0.f, 1.f);
    return std::hypot(x - ax - t*dx, y - ay - t*dy);
}
}

std::vector<uint8_t> render_prompt(const std::string& label, int width, int height) {
    // Keep a transparent gutter between neighboring sprites. Draw the symbols
    // geometrically so a system font is never required for controller prompts.
    std::vector<uint8_t> result(size_t(width) * height * 4);
    std::string text = label;
    if (text == "—") text = "-";
    if (text == "↑") text = "Up";
    if (text == "↓") text = "Dn";
    if (text == "←") text = "Lt";
    if (text == "→") text = "Rt";
    const int symbol = text == "×" ? 1 : text == "○" ? 2 : text == "□" ? 3 : text == "△" ? 4 : 0;
    SDL_Surface* font = nullptr;
    if (!symbol && !text.empty()) {
        constexpr int em = SDL_DEBUG_TEXT_FONT_CHARACTER_SIZE;
        font = SDL_CreateSurface(int(text.size()) * em, em, SDL_PIXELFORMAT_RGBA32);
        if (font) {
            auto* renderer = SDL_CreateSoftwareRenderer(font);
            if (renderer) {
                SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
                SDL_RenderClear(renderer);
                SDL_SetRenderDrawColor(renderer, 255, 255, 255, 255);
                SDL_RenderDebugText(renderer, 0, 0, text.c_str());
                SDL_FlushRenderer(renderer);
                SDL_DestroyRenderer(renderer);
            }
        }
    }
    const float w = float(width), h = float(height);
    const float border = std::max(.9f, std::min(w,h)*.067f);
    const float radius = std::min(w,h)*.19f, inset = 1.f;
    const float size = std::min(w,h)*.45f;
    const float scale = font ? std::min((w-2*border-3)/font->w, (h-2*border-3)/font->h) : 1.f;
    for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
        int covered = 0, light = 0;
        for (int sy = 0; sy < 3; ++sy) for (int sx = 0; sx < 3; ++sx) {
            const float u = x + (sx+.5f)/3 - w/2, v = y + (sy+.5f)/3 - h/2;
            const float dx = std::abs(u) - (w/2-radius-inset), dy = std::abs(v) - (h/2-radius-inset);
            const float edge = std::hypot(std::max(dx,0.f),std::max(dy,0.f)) + std::min(std::max(dx,dy),0.f) - radius;
            if (edge > 0) continue;
            ++covered;
            const float a = u/size, b = v/size;
            bool ink = false;
            switch (symbol) {
            case 1: ink = std::min(segment(a,b,-.51f,-.51f,.51f,.51f),segment(a,b,.51f,-.51f,-.51f,.51f)) < .13f; break;
            case 2: ink = std::abs(std::hypot(a,b)-.59f) < .12f; break;
            case 3: ink = std::abs(std::max(std::abs(a),std::abs(b))-.53f) < .12f; break;
            case 4: ink = std::min({segment(a,b,0,-.65f,.65f,.50f),segment(a,b,.65f,.50f,-.65f,.50f),
                                    segment(a,b,-.65f,.50f,0,-.65f)}) < .12f; break;
            default:
                if (font && scale > 0) {
                    const int tx = int(std::floor(u/scale + font->w/2.f)), ty = int(std::floor(v/scale + font->h/2.f));
                    if (tx >= 0 && ty >= 0 && tx < font->w && ty < font->h)
                        ink = static_cast<const uint8_t*>(font->pixels)[ty*font->pitch+4*tx] > 127;
                }
            }
            light += ink ? 255 : edge > -border ? 166 : 29;
        }
        if (!covered) continue;
        auto* pixel = &result[(size_t(y)*width+x)*4];
        pixel[0] = pixel[1] = pixel[2] = uint8_t(light/covered);
        pixel[3] = uint8_t(255*covered/9);
    }
    if (font) SDL_DestroySurface(font);
    return result;
}
}
