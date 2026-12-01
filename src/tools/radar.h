#pragma once
#include <cstdint>
#include <memory>
#include <span>

// The Game Boy Advance end of Command Mission's link cable. Its only program
// is the multiboot image supplied by the player's GameCube disc.
class TreasureRadar {
public:
    static constexpr unsigned width = 240, height = 160;
    TreasureRadar();
    ~TreasureRadar();
    bool boot(std::span<const uint8_t> image);
    void frame(uint32_t gba_keys = 0);
    void sync(uint32_t gba_keys = 0);
    size_t transfer(std::span<const uint8_t> command, std::span<uint8_t> reply);
    std::span<const uint32_t> pixels() const;

private:
    struct State;
    std::unique_ptr<State> state;
};
