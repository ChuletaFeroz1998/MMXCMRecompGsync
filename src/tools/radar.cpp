#include "radar.h"
#include <mgba/core/core.h>
#include <mgba/core/log.h>
#include <mgba/core/timing.h>
#include <mgba/gba/core.h>
#include <mgba/internal/gba/gba.h>
#include <mgba/internal/gba/io.h>
#include <mgba/internal/gba/sio.h>
#include <mgba-util/vfs.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>

struct TreasureRadar::State {
    using Clock = std::chrono::steady_clock;
    mCore* core = nullptr;
    GBASIODriver driver{};
    std::array<uint32_t, width * height> screen{};
    Clock::time_point epoch;
    uint32_t epoch_cycles = 0;

    uint32_t cycles() const { return uint32_t(mTimingCurrentTime(core->timing)); }
    void run_until(uint32_t target) {
        // The GBA master clock wraps every 256 seconds.
        while (int32_t(target - cycles()) > 0) core->runLoop(core);
    }
    void set_epoch(Clock::time_point now) {
        epoch = now;
        epoch_cycles = cycles();
    }

    ~State() {
        if (core) {
            mCoreConfigDeinit(&core->config);
            core->deinit(core);
        }
    }
};

TreasureRadar::TreasureRadar() = default;
TreasureRadar::~TreasureRadar() = default;

bool TreasureRadar::boot(std::span<const uint8_t> image) {
    if (image.size() < 0xe4 || image.size() > SIZE_WORKING_RAM) return false;
    static mLogger logger{[](mLogger*, int, mLogLevel level, const char* format, va_list args) {
        if (!(level & (mLOG_ERROR | mLOG_FATAL))) return;
        std::fputs("Treasure Radar: ", stderr);
        std::vfprintf(stderr, format, args);
        std::fputc('\n', stderr);
    }, nullptr};
    mLogSetDefaultLogger(&logger);
    auto next = std::make_unique<State>();
    mCore* core = GBACoreCreate();
    if (!core || !core->init(core)) {
        std::free(core);
        return false;
    }
    next->core = core;
    mCoreInitConfig(core, nullptr);
    core->opts.useBios = false;
    core->setVideoBuffer(core, next->screen.data(), width);
    auto* gba = static_cast<GBA*>(core->board);
    GBASIOJOYCreate(&next->driver);
    GBASIOSetDriver(&gba->sio, &next->driver, SIO_JOYBUS);
    VFile* file = VFileMemChunk(image.data(), image.size());
    if (!file) return false;
    if (!GBALoadMB(gba, file)) {
        file->close(file);
        return false;
    }
    core->reset(core);
    // The GBA BIOS hands a Joybus download to the ARM entry at E0 and
    // records its transfer mode at C4 in work RAM (GBATEK, Cartridge Header).
    core->busWrite8(core, 0x020000c4, 1);
    const uint32_t entry = 0x020000e0;
    if (!core->writeRegister(core, "pc", &entry)) return false;

    // The downloaded bootstrap sends its four-byte game code. The uploader
    // echoes it before the radar decompresses and starts its serial handler.
    std::array<uint8_t, 5> bytes{};
    for (int i = 0; i < 120; ++i) {
        core->runFrame(core);
        GBASIOJOYSendCommand(&next->driver, JOY_POLL, bytes.data());
        if (bytes[2] & 8) break;
    }
    if (!(bytes[2] & 8)) return false;
    GBASIOJOYSendCommand(&next->driver, JOY_TRANS, bytes.data());
    if (!std::equal(bytes.begin(), bytes.begin() + 4, image.begin() + 0xac)) return false;
    core->runFrame(core);
    GBASIOJOYSendCommand(&next->driver, JOY_RECV, bytes.data());
    for (int i = 0; i < 120; ++i) {
        core->runFrame(core);
        if (gba->memory.io[REG_JOYCNT >> 1] & 0x40) {
            next->set_epoch(State::Clock::now());
            state = std::move(next);
            return true;
        }
    }
    return false;
}

void TreasureRadar::frame(uint32_t gba_keys) {
    if (!state) return;
    state->core->setKeys(state->core, gba_keys);
    state->core->runFrame(state->core);
    state->set_epoch(State::Clock::now());
}

void TreasureRadar::sync(uint32_t gba_keys) {
    if (!state) return;
    mCore* core = state->core;
    core->setKeys(core, gba_keys);
    auto now = State::Clock::now();
    auto elapsed = std::chrono::duration<double>(now - state->epoch).count();
    // Do not run hours of missed handheld frames after the Mac wakes up.
    if (elapsed > 2) {
        state->set_epoch(now);
        return;
    }
    uint32_t target = state->epoch_cycles + uint32_t(elapsed * core->frequency(core));
    if (int32_t(target - state->cycles()) > core->frequency(core) / 4) {
        state->set_epoch(now);
        return;
    }
    state->run_until(target);
    if (elapsed >= 1) state->set_epoch(now);
}

size_t TreasureRadar::transfer(std::span<const uint8_t> command, std::span<uint8_t> reply) {
    if (command.empty()) return 0;
    auto op = static_cast<GBASIOJOYCommand>(command.front());
    if (!state) {
        if (op != JOY_POLL && op != JOY_RESET) return 0;
        constexpr std::array<uint8_t, 3> waiting{0, 4, 0};
        const size_t count = std::min(waiting.size(), reply.size());
        std::copy_n(waiting.begin(), count, reply.begin());
        return count;
    }
    if (op != JOY_POLL && op != JOY_RESET && op != JOY_TRANS && op != JOY_RECV) return 0;
    std::array<uint8_t, 5> bytes{};
    if (op == JOY_RECV) {
        if (command.size() < 5) return 0;
        std::copy_n(command.begin() + 1, 4, bytes.begin());
    }
    const size_t length = GBASIOJOYSendCommand(&state->driver, op, bytes.data());
    const size_t count = std::min(length, reply.size());
    std::copy_n(bytes.begin(), count, reply.begin());
    // SI completes immediately on the host. Give the handheld a wire
    // transaction's worth of cycles to service its serial IRQ before the
    // GameCube immediately asks for the new status. sync() counts these
    // cycles toward the same handheld clock.
    if (op != JOY_POLL) state->run_until(state->cycles() + 2048);
    return count;
}

std::span<const uint32_t> TreasureRadar::pixels() const {
    return state ? std::span<const uint32_t>{state->screen} : std::span<const uint32_t>{};
}
