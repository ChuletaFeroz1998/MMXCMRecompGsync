#include "padrecord.h"
#include "rt.h"
#include <cstdio>
#include <cstring>
#include <string>

namespace {
FILE* replay = nullptr;
FILE* recording = nullptr;
bool one_per_field = false, have_sample = false;
uint32_t replay_high = 0, replay_low = 0;
}

void gc_input_open(const char* disc_id, const char* replay_path, const char* record_path) {
    const std::string region = std::string(" ") + disc_id + "\n";
    const std::string header = "GCPAD2" + region;
    if (replay_path) {
        replay = std::fopen(replay_path, "rb");
        char line[32];
        if (!replay || !std::fgets(line, sizeof line, replay))
            rt_die("input: cannot read %s", replay_path);
        one_per_field = line == "GCPAD1" + region;
        if (!one_per_field && line != header)
            rt_die("input: %s is not a recording for %s", replay_path, disc_id);
    }
    if (record_path) {
        recording = std::fopen(record_path, "wbx");
        if (!recording) rt_die("input: cannot create new recording %s", record_path);
        if (std::fwrite(header.data(), 1, header.size(), recording) != header.size())
            rt_die("input: cannot write recording header");
    }
}

void gc_input_sample(uint32_t& high, uint32_t& low, bool advance_legacy) {
    uint8_t packet[8];
    if (replay && (!one_per_field || advance_legacy || !have_sample)) {
        size_t count = std::fread(packet, 1, sizeof packet, replay);
        if (count == 0 && std::feof(replay)) {
            std::fclose(replay);
            replay = nullptr;
            rt_log("input: recording ended, live input resumed");
        } else {
            if (count != sizeof packet) rt_die("input: incomplete GameCube pad sample");
            replay_high = replay_low = 0;
            for (int i = 0; i < 4; ++i) {
                replay_high = replay_high << 8 | packet[i];
                replay_low = replay_low << 8 | packet[4 + i];
            }
            have_sample = true;
        }
    }
    if (replay) {
        high = replay_high;
        low = replay_low;
    }
    if (recording) {
        for (int i = 0; i < 4; ++i) {
            packet[i] = uint8_t(high >> (24 - 8 * i));
            packet[4 + i] = uint8_t(low >> (24 - 8 * i));
        }
        // The runtime uses _Exit, also on a normal stop. Keep the latest poll.
        if (std::fwrite(packet, 1, sizeof packet, recording) != sizeof packet || std::fflush(recording))
            rt_die("input: cannot write GameCube pad sample");
    }
}
