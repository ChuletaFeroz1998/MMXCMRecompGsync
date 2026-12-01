#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <span>
#include <vector>

// Slot A's serial flash device. The raw file contains the same 8 KiB blocks
// that the game's own CARD library reads, allocates and checksums.
class GameCubeCard {
public:
    explicit GameCubeCard(const std::filesystem::path& path, bool japanese = false);
    std::array<uint8_t, 12> flash_id() const;
    void select(bool selected);
    uint8_t transfer(uint8_t byte);
    bool interrupt();

private:
    using File = std::unique_ptr<std::FILE, decltype(&std::fclose)>;
    using Clock = std::chrono::steady_clock;
    File lock{nullptr, std::fclose}, file{nullptr, std::fclose};
    std::vector<uint8_t> bytes;
    std::array<uint8_t, 128> page{};
    uint32_t address = 0, cursor = 0;
    uint8_t command = 0, status = 0x41;  // ready, and recognized by the IPL
    bool irq_enabled = false, irq_pending = false;
    Clock::time_point complete_at{};

    void finish_program();
    void flush_range(size_t start, std::span<const uint8_t> data, uint8_t error_bit);
    void update();
};
