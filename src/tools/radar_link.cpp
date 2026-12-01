#include "radar.h"
#include "radar_window.h"
#include "rt.h"
#include "video.h"
#include <algorithm>
#include <array>
#include <mutex>

namespace {
constexpr unsigned radar_port = 3;  // Fourth socket on the GameCube
TreasureRadar radar;
std::mutex link_mutex;
PPCFunc original_upload;
uint32_t handheld_keys = 0;

size_t transact(std::span<const uint8_t> command, std::span<uint8_t> response) {
    std::lock_guard lock(link_mutex);
    radar.sync(handheld_keys);
    return radar.transfer(command, response);
}

bool in_mem1(uint32_t address, uint32_t size) {
    address &= ~0x40000000u;  // Accept the cached and uncached mappings.
    return address >= 0x80000000 && address < 0x81800000 && size <= 0x81800000 - address;
}

void upload(PPCContext& c) {
    if (c.r[3] != radar_port || video_classic(radar_port).connected) {
        original_upload(c);
        return;
    }
    const uint32_t buffer = c.r[6], size = c.r[7], status = c.r[8], callback = c.r[9];
    const int32_t speed = static_cast<int32_t>(c.r[5]);
    if (size < 0xe4 || size > 0x40000 || !in_mem1(buffer, size) || (status && !in_mem1(status, 1))
        || c.r[4] > 6 || speed < -4 || speed > 4
        || !std::equal(host(buffer) + 0xac, host(buffer) + 0xb0, host(0x80000000))) {
        c.r[3] = 4;  // Invalid JoyBoot argument, as in the original SDK.
        return;
    }
    {
        std::lock_guard lock(link_mutex);
        if (!radar.boot({host(buffer), size})) {
            rt_log("Treasure Radar: handheld failed to start its %u-byte disc program", size);
            c.r[3] = 1;  // GBA_NOT_READY
            return;
        }
        handheld_keys = 0;
        if (status) {
            std::array<uint8_t, 3> response{};
            constexpr std::array<uint8_t, 1> poll{0};
            radar.transfer(poll, response);
            st8(status, response[2]);
        }
    }
    if (video_enabled()) show_radar_window();
    rt_log("Treasure Radar: booted %.4s on GameCube port %u", host(buffer) + 0xac, radar_port + 1);
    // The BIOS download has completed. Let the game's own completion handler
    // resume its normal port detection, regional handshake and field updates.
    if (callback) {
        PPCContext completion = c;
        completion.r[4] = 0;
        ppc_call_indirect(completion, callback);
    }
    c.r[3] = 0;  // GBA_READY
}
}

void read_radar_lcd(std::span<uint32_t> pixels, uint32_t keys) {
    std::lock_guard lock(link_mutex);
    handheld_keys = keys;
    radar.sync(keys);
    auto lcd = radar.pixels();
    if (pixels.size() == lcd.size()) std::copy(lcd.begin(), lcd.end(), pixels.begin());
}

void install_radar() {
    original_upload = ppc_hook("GBAJoyBootAsync", upload);
    if (original_upload) hw_attach_si_device(radar_port, transact);
}
