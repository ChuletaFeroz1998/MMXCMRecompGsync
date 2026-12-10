#pragma once
struct SDL_Window;
// Presentation through a DXGI flip-model swap chain on the game's window. GL draws into a
// texture shared with D3D11 (WGL_NV_DX_interop, or a CPU copy without it).
//   HDR: Windows Advanced Color, linear scRGB in FP16.
//   VRR: 8-bit sRGB, for G-SYNC and FreeSync. Flip-model presentation is what lets the
//        driver vary the refresh rate in a borderless window; with VSync off the chain
//        also allows tearing above the display's range.
#ifdef _WIN32
bool hdr_display_active(SDL_Window* window);
float hdr_display_peak();
unsigned hdr_begin(SDL_Window* window, int width, int height);
unsigned vrr_begin(SDL_Window* window, int width, int height);
void present_chain_vrr(bool on);   // created chains may tear (DXGI_FEATURE_PRESENT_ALLOW_TEARING)
bool hdr_present(bool vsync);
void hdr_close();
#else
inline bool hdr_display_active(SDL_Window*) { return false; }
inline float hdr_display_peak() { return 0; }
inline unsigned hdr_begin(SDL_Window*, int, int) { return 0; }
inline unsigned vrr_begin(SDL_Window*, int, int) { return 0; }
inline void present_chain_vrr(bool) {}
inline bool hdr_present(bool) { return false; }
inline void hdr_close() {}
#endif
