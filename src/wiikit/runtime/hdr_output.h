#pragma once
struct SDL_Window;
#ifdef _WIN32
bool hdr_display_active(SDL_Window* window);
float hdr_display_peak();
unsigned hdr_begin(SDL_Window* window, int width, int height);
bool hdr_present(bool vsync);
void hdr_close();
#else
inline bool hdr_display_active(SDL_Window*) { return false; }
inline float hdr_display_peak() { return 0; }
inline unsigned hdr_begin(SDL_Window*, int, int) { return 0; }
inline bool hdr_present(bool) { return false; }
inline void hdr_close() {}
#endif
