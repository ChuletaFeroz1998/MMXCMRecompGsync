#pragma once
#include "video.h"
#include <string>

enum class GraphicsPage { Hidden, Options, Selected, Graphics, NewGameDifficulty };
#ifdef _WIN32
inline constexpr int graphics_menu_rows = 14;
#else
inline constexpr int graphics_menu_rows = 11;
#endif
struct GraphicsMenu {
    GraphicsPage page = GraphicsPage::Hidden;
    int language = 0, row = 0;
    GraphicsSettings draft;
    GraphicsResult result = GraphicsResult::Ready;
    bool sixty_hz_now = false;   // the video mode the game is running in
    bool operator==(const GraphicsMenu&) const = default;
};
GraphicsMenu graphics_menu_snapshot();
bool paint_graphics_menu(int width, int height, std::vector<uint8_t>& pixels);
void install_graphics_menu();
std::span<const controls::PromptRect> game_prompt_atlas(uint64_t content, int width, int height);

struct GraphicsCanvas {
    virtual void fill(int x, int top, int w, int h, uint32_t rgb) = 0;
    virtual void label(const std::string& text, int x, int top, int w, int size, bool right = false) = 0;
};

void draw_graphics_menu(const GraphicsMenu& menu, GraphicsCanvas& canvas);
bool rasterize_graphics_menu(const GraphicsMenu& menu, int width, int height, std::vector<uint8_t>& pixels);
