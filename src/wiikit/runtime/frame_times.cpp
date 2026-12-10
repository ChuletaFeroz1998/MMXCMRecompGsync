#include "frame_times.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
using Clock = std::chrono::steady_clock;
struct Point {
    double time = 0;
    float ms = 0;
    bool extra = false;
};
std::array<Point, 640> history{};
size_t next = 0, count = 0;
double last_game = 0, last_swap = 0, last_extra = 0, last_paint = 0;
float game_ms = 0, extra_ms = 0;
double milliseconds() { return std::chrono::duration<double, std::milli>(Clock::now().time_since_epoch()).count(); }
} // namespace

void record_frame_time(FrameEvent event, uint64_t frame, bool enabled) {
    static FILE *trace = [] {
        const char *p = std::getenv("MMXCM_FRAME_TIMES");
        return p && *p ? std::fopen(p, "wbx") : nullptr;
    }();
    if (!enabled && !trace) {
        count = 0;
        last_game = last_swap = last_extra = 0;
        return;
    }
    const double now = milliseconds();
    const bool game = event == FrameEvent::Game, extra = event == FrameEvent::Interpolated;
    double &previous = game ? last_game : last_swap;
    if (trace) {
        std::fprintf(trace, "%.4f,%llu,%s\n", now, static_cast<unsigned long long>(frame),
                     game    ? "game"
                     : extra ? "interpolated"
                     : event == FrameEvent::Repeat ? "repeat"
                             : "present");
        if (game && frame % 40 == 0)
            std::fflush(trace);
    }
    if (enabled && previous > 0 && (game || extra)) {
        const float delta = float(now - previous);
        history[next] = {now, delta, extra};
        next = (next + 1) % history.size();
        count = std::min(history.size(), count + 1);
        if (extra) {
            extra_ms = delta;
            last_extra = now;
        } else
            game_ms = delta;
    }
    previous = now;
}

SDL_Surface *frame_time_graph() {
    constexpr int w = 246, h = 80;
    constexpr float plot_left = 29, plot_right = w - 5, top = 29, bottom = h - 5;
    static SDL_Surface *pixels = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
    static SDL_Renderer *canvas = pixels ? SDL_CreateSoftwareRenderer(pixels) : nullptr;
    const double now = milliseconds();
    if (!canvas || now - last_paint < 65)
        return nullptr;
    last_paint = now;
    SDL_SetRenderDrawColor(canvas, 8, 12, 18, 225);
    SDL_RenderClear(canvas);
    auto label = [&](int y, bool extra) {
        char value[34];
        const bool available = extra ? last_extra && now - last_extra < 500 : game_ms > 0;
        if (available)
            std::snprintf(value, sizeof value, "%s %.1f ms", extra ? "Interpolated" : "Game",
                          extra ? extra_ms : game_ms);
        else
            std::snprintf(value, sizeof value, "%s -- ms", extra ? "Interpolated" : "Game");
        SDL_SetRenderDrawColor(canvas, extra ? 254 : 102, extra ? 184 : 228, extra ? 80 : 174, 255);
        SDL_RenderDebugText(canvas, 5, float(y), value);
    };
    label(3, false);
    label(14, true);
    float peak = 34.f;
    for (const auto &pt : history)
        if (pt.time >= now - 2000)
            peak = std::max(peak, pt.ms);
    const float range = std::max(40.f, std::ceil(peak / 20.f) * 20.f);
    SDL_SetRenderDrawColor(canvas, 126, 138, 148, 255);
    for (int i = 0; i < 3; ++i) {
        const float y = top + (bottom - top) * i / 2;
        char tick[12];
        std::snprintf(tick, sizeof tick, "%.0f", range * (2 - i) / 2);
        SDL_RenderDebugText(canvas, 3, std::min(y - 3.f, float(h - 9)), tick);
        SDL_RenderLine(canvas, plot_left, y, plot_right, y);
    }
    std::array<SDL_FPoint, 2> last{};
    for (size_t i = 0; i < count; ++i) {
        const auto &p = history[(next + history.size() - count + i) % history.size()];
        if (p.time < now - 2000)
            continue;
        float x = plot_right - float((now - p.time) / 2000) * (plot_right - plot_left);
        float y = bottom - std::clamp(p.ms / range, 0.f, 1.f) * (bottom - top);
        auto &prev = last[p.extra];
        SDL_SetRenderDrawColor(canvas, p.extra ? 254 : 102, p.extra ? 184 : 228, p.extra ? 80 : 174, 255);
        if (prev.x && x - prev.x < 18)
            SDL_RenderLine(canvas, prev.x, prev.y, x, y);
        else
            SDL_RenderPoint(canvas, x, y);
        prev = {x, y};
    }
    SDL_FlushRenderer(canvas);
    return pixels;
}
