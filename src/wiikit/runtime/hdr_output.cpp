// Windows Advanced Color output. GL renders linear scRGB into an FP16 texture.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "hdr_output.h"
#include "gl.h"
#include "rt.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <d3d11.h>
#include <dxgi1_6.h>
#include <vector>
#include <windows.h>
#include <wrl/client.h>

namespace {
using Microsoft::WRL::ComPtr;
HMONITOR monitor;
bool enabled;
float peak;
Uint64 next_check, retry_after;
ComPtr<IDXGIAdapter1> adapter;
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
ComPtr<IDXGISwapChain3> chain;
ComPtr<ID3D11Texture2D> shared;
HANDLE interop, object;
GLuint texture, framebuffer;
int width, height;
std::vector<uint16_t> readback;
using Open = HANDLE(WINAPI *)(void *);
using Close = BOOL(WINAPI *)(HANDLE);
using Register = HANDLE(WINAPI *)(HANDLE, void *, GLuint, GLenum, GLenum);
using Unregister = BOOL(WINAPI *)(HANDLE, HANDLE);
using Lock = BOOL(WINAPI *)(HANDLE, GLint, HANDLE *);
Open open_interop;
Close close_interop;
Register register_texture;
Unregister unregister_texture;
Lock lock_gl, unlock_gl;

HWND hwnd(SDL_Window *window) {
    return static_cast<HWND>(
        SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
}
void release_surface() {
    if (object)
        unregister_texture(interop, object);
    object = nullptr;
    if (interop)
        close_interop(interop);
    interop = nullptr;
    glDeleteFramebuffers(1, &framebuffer);
    glDeleteTextures(1, &texture);
    framebuffer = texture = 0;
    shared.Reset();
    readback.clear();
}
void failed(const char *step, HRESULT code) {
    rt_log("HDR: %s failed (%08lx), using SDR", step, (unsigned long)code);
    hdr_close();
    retry_after = SDL_GetTicks() + 5000;
}
bool create_chain(HWND window, int w, int h) {
    ComPtr<IDXGIFactory2> factory;
    if (!adapter || FAILED(adapter->GetParent(IID_PPV_ARGS(&factory))))
        return false;
    HRESULT hr = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                   nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context);
    if (FAILED(hr)) {
        failed("D3D11 device", hr);
        return false;
    }
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = w;
    desc.Height = h;
    desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    ComPtr<IDXGISwapChain1> created;
    hr = factory->CreateSwapChainForHwnd(device.Get(), window, &desc, nullptr, nullptr, &created);
    if (FAILED(hr) || FAILED(hr = created.As(&chain))) {
        failed("FP16 swap chain", hr);
        return false;
    }
    UINT supported = 0;
    constexpr auto space = DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709;
    if (FAILED(hr = chain->CheckColorSpaceSupport(space, &supported)) ||
        !(supported & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT) || FAILED(hr = chain->SetColorSpace1(space))) {
        failed("linear scRGB color space", hr);
        return false;
    }
    factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER);
    width = w;
    height = h;
    return true;
}
bool create_surface() {
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    HRESULT hr = device->CreateTexture2D(&desc, nullptr, &shared);
    if (FAILED(hr)) {
        failed("FP16 presentation surface", hr);
        return false;
    }
    glGenTextures(1, &texture);
    {
        // WGL extensions have their own registry, separate from GL extensions.
        open_interop = reinterpret_cast<Open>(SDL_GL_GetProcAddress("wglDXOpenDeviceNV"));
        close_interop = reinterpret_cast<Close>(SDL_GL_GetProcAddress("wglDXCloseDeviceNV"));
        register_texture = reinterpret_cast<Register>(SDL_GL_GetProcAddress("wglDXRegisterObjectNV"));
        unregister_texture = reinterpret_cast<Unregister>(SDL_GL_GetProcAddress("wglDXUnregisterObjectNV"));
        lock_gl = reinterpret_cast<Lock>(SDL_GL_GetProcAddress("wglDXLockObjectsNV"));
        unlock_gl = reinterpret_cast<Lock>(SDL_GL_GetProcAddress("wglDXUnlockObjectsNV"));
        if (open_interop && close_interop && register_texture && unregister_texture && lock_gl && unlock_gl)
            interop = open_interop(device.Get());
        if (interop)
            object = register_texture(interop, shared.Get(), texture, GL_TEXTURE_2D,
                                      0x0002 /* WGL_ACCESS_WRITE_DISCARD_NV */);
    }
    glGenFramebuffers(1, &framebuffer);
    if (!object) {
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        readback.resize(size_t(width) * height * 4);
    }
    rt_log("HDR: FP16 linear scRGB %d x %d, display %.0f nits, %s", width, height, peak,
           object ? "GPU interop" : "FP16 transfer");
    return true;
}
} // namespace

void hdr_close() {
    release_surface();
    chain.Reset();
    if (context) {
        context->ClearState();
        context->Flush();
    }
    context.Reset();
    device.Reset();
    width = height = 0;
}
float hdr_display_peak() { return peak; }
bool hdr_display_active(SDL_Window *window) {
    HMONITOR current = MonitorFromWindow(hwnd(window), MONITOR_DEFAULTTONEAREST);
    const auto now = SDL_GetTicks();
    if (current == monitor && now < next_check)
        return enabled && now >= retry_after;
    next_check = now + 1000;
    const bool old = enabled;
    enabled = false;
    ComPtr<IDXGIFactory1> factory;
    ComPtr<IDXGIAdapter1> found;
    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
        for (UINT i = 0; !found; ++i) {
            ComPtr<IDXGIAdapter1> a;
            if (FAILED(factory->EnumAdapters1(i, &a)))
                break;
            for (UINT j = 0;; ++j) {
                ComPtr<IDXGIOutput> out;
                ComPtr<IDXGIOutput6> output;
                if (FAILED(a->EnumOutputs(j, &out)))
                    break;
                DXGI_OUTPUT_DESC1 d{};
                if (SUCCEEDED(out.As(&output)) && SUCCEEDED(output->GetDesc1(&d)) && d.Monitor == current) {
                    found = a;
                    enabled = d.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020;
                    peak = d.MaxLuminance >= 80 ? d.MaxLuminance : 1000;
                    break;
                }
            }
        }
    }
    if (current != monitor || old != enabled) {
        hdr_close();
        retry_after = 0;
        rt_log("HDR: monitor %s, peak %.0f nits", enabled ? "HDR" : "SDR", peak);
    }
    monitor = current;
    adapter = found;
    return enabled && now >= retry_after;
}
unsigned hdr_begin(SDL_Window *window, int w, int h) {
    if (w <= 0 || h <= 0 || !enabled || SDL_GetTicks() < retry_after)
        return 0;
    if (!chain && !create_chain(hwnd(window), w, h))
        return 0;
    if (w != width || h != height) {
        release_surface();
        HRESULT hr = chain->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0);
        if (FAILED(hr)) {
            failed("resize", hr);
            return 0;
        }
        width = w;
        height = h;
    }
    if (!texture && !create_surface())
        return 0;
    if (object && !lock_gl(interop, 1, &object)) {
        failed("shared texture lock", E_FAIL);
        return 0;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        if (object)
            unlock_gl(interop, 1, &object);
        failed("OpenGL presentation surface", E_FAIL);
        return 0;
    }
    return framebuffer;
}
bool hdr_present(bool vsync) {
    if (!object) {
        glReadPixels(0, 0, width, height, GL_RGBA, GL_HALF_FLOAT, readback.data());
        context->UpdateSubresource(shared.Get(), 0, nullptr, readback.data(), width * 8, 0);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (object && !unlock_gl(interop, 1, &object)) {
        failed("shared texture unlock", E_FAIL);
        return false;
    }
    ComPtr<ID3D11Texture2D> back;
    HRESULT hr = chain->GetBuffer(0, IID_PPV_ARGS(&back));
    if (SUCCEEDED(hr)) {
        context->CopyResource(back.Get(), shared.Get());
        hr = chain->Present(vsync ? 1 : 0, 0);
    }
    if (FAILED(hr)) {
        failed("present", hr);
        return false;
    }
    return true;
}
