#pragma once
#include <cstdint>
#include <span>

void show_radar_window();
void read_radar_lcd(std::span<uint32_t> pixels, uint32_t keys);
