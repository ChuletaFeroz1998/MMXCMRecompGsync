#include "texture_packs.h"
#include "rt.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>

namespace fs = std::filesystem;
namespace {
using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
std::string utf8(const fs::path &path) {
    auto name = path.u8string();
    return {name.begin(), name.end()};
}
fs::path level_path(const fs::path &first, int level) {
    if (!level)
        return first;
    auto path = first;
    path.replace_extension(".mip" + std::to_string(level) + ".png");
    return path;
}
bool pack_id(const std::string &id) {
    return !id.empty() && id.size() <= 64 &&
           id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") == std::string::npos;
}
bool png_dimensions(const fs::path &path, int &w, int &h) {
    uint8_t head[24]{};
    std::ifstream input(path, std::ios::binary);
    if (!input.read(reinterpret_cast<char *>(head), sizeof head) || std::memcmp(head, "\x89PNG\r\n\x1a\n", 8) ||
        std::memcmp(head + 12, "IHDR", 4))
        return false;
    auto number = [](const uint8_t *p) {
        return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
    };
    const auto x = number(head + 16), y = number(head + 20);
    if (!x || !y || x > 8192 || y > 8192 || uint64_t(x) * y > 32u * 1024 * 1024)
        return false;
    w = int(x);
    h = int(y);
    return true;
}
} // namespace
std::string DiscTexture::identifier() const {
    char id[110];
    std::snprintf(id, sizeof id, "gx-%dx%d-f%d-m%d-%016llx-%016llx", width, height, format, levels,
                  static_cast<unsigned long long>(content), static_cast<unsigned long long>(palette));
    return id;
}
void TexturePacks::open(const fs::path &directory) {
    images.clear();
    exported.clear();
    rejected.clear();
    std::error_code ec;
    originals = directory / "Originals";
    export_originals = fs::is_regular_file(directory / "export.enabled", ec);
    if (export_originals) {
        fs::create_directories(originals, ec);
        if (ec)
            export_originals = false;
    }
    std::ifstream order(directory / "packs.txt");
    std::string line;
    if (!std::getline(order, line) || line != "MMXCM-texture-packs-v1")
        return;
    while (std::getline(order, line)) {
        if (!line.starts_with("1\t") || !pack_id(line.substr(2)))
            continue;
        auto folder = directory / "Installed" / line.substr(2);
        for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
            if (!it->is_regular_file(ec) || it->is_symlink(ec))
                continue;
            auto name = utf8(it->path().stem());
            if (name.starts_with("gx-") && name.find('.') == std::string::npos && it->path().extension() == ".png")
                images.try_emplace(name, it->path());
        }
        ec.clear();
    }
}
std::vector<ReplacementLevel> TexturePacks::find(const DiscTexture &info, const uint8_t *original) {
    const auto id = info.identifier();
    if (export_originals && exported.insert(id).second) {
        const auto first = originals / (id + ".png");
        for (int level = 0; level < info.levels; ++level) {
            int w = std::max(1, info.width >> level), h = std::max(1, info.height >> level);
            auto path = level_path(first, level);
            std::error_code ec;
            if (!fs::exists(path, ec)) {
                Surface surface(
                    SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, const_cast<uint8_t *>(original), w * 4),
                    SDL_DestroySurface);
                if (surface && !SDL_SavePNG(surface.get(), utf8(path).c_str()))
                    rt_log("texture packs: cannot export %s", id.c_str());
            }
            original += size_t(w) * h * 4;
        }
    }
    auto it = images.find(id);
    if (it == images.end() || rejected.contains(id))
        return {};
    std::vector<ReplacementLevel> levels;
    std::error_code ec;
    for (int i = 0;; ++i) {
        auto path = level_path(it->second, i);
        if (i && !fs::is_regular_file(path, ec))
            break;
        int w = 0, h = 0;
        bool valid = png_dimensions(path, w, h);
        if (valid && !i)
            valid = w >= info.width && w % info.width == 0 && int64_t(w) * info.height == int64_t(h) * info.width;
        if (valid && i)
            valid = w == std::max(1, levels.front().width >> i) && h == std::max(1, levels.front().height >> i);
        Surface loaded(valid ? SDL_LoadPNG(utf8(path).c_str()) : nullptr, SDL_DestroySurface);
        Surface surface(loaded ? SDL_ConvertSurface(loaded.get(), SDL_PIXELFORMAT_RGBA32) : nullptr,
                        SDL_DestroySurface);
        if (!surface || surface->w != w || surface->h != h) {
            rt_log("texture packs: invalid image %s, using the disc texture", utf8(path).c_str());
            rejected.insert(id);
            return {};
        }
        auto &level = levels.emplace_back(ReplacementLevel{w, h, std::vector<uint8_t>(size_t(w) * h * 4)});
        for (int y = 0; y < h; ++y)
            std::memcpy(level.rgba.data() + size_t(y) * w * 4,
                        static_cast<uint8_t *>(surface->pixels) + size_t(y) * surface->pitch, size_t(w) * 4);
        if (w == 1 && h == 1)
            break;
    }
    return levels;
}
