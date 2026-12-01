#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct DiscTexture {
    int width, height, format, levels;
    uint64_t content, palette;
    std::string identifier() const;
};
struct ReplacementLevel {
    int width, height;
    std::vector<uint8_t> rgba;
};

class TexturePacks {
  public:
    void open(const std::filesystem::path &directory);
    bool active() const { return export_originals || !images.empty(); }
    std::vector<ReplacementLevel> find(const DiscTexture &texture, const uint8_t *original);

  private:
    bool export_originals = false;
    std::filesystem::path originals;
    std::unordered_map<std::string, std::filesystem::path> images;
    std::unordered_set<std::string> exported, rejected;
};
