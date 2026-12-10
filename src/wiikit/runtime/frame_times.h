#pragma once
#include <SDL3/SDL.h>
#include <cstdint>

enum class FrameEvent { Game, Present, Interpolated, Repeat };
// One instance on the rendering thread. Game measures source-frame intervals.
// Interpolated measures the time since the preceding window presentation.
// Repeat is a still picture shown again to keep a frame-rate target.
void record_frame_time(FrameEvent event, uint64_t game_frame, bool graph_enabled);
SDL_Surface *frame_time_graph();
