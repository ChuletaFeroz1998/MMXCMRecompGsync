#include "gx_motion.h"
#include "video.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <unordered_map>

namespace {
void hash_word(uint64_t& hash, uint32_t w) { hash = (hash ^ w) * 1099511628211ull; }
float displacement(const GxPose& a, const GxPose& b) {
    if (a.vertices.size() != b.vertices.size()) return std::numeric_limits<float>::infinity();
    float worst = 0;
    bool visible = false;
    const size_t last = a.vertices.size() - 1;
    for (size_t k = 0; k <= 6; ++k) {
        const auto& p = a.vertices[k * last / 6];
        const auto& q = b.vertices[k * last / 6];
        if (p.w < 0.01f && q.w < 0.01f) continue;
        if (p.w < 0.01f || q.w < 0.01f) return 1;
        float x = q.x / q.w, y = q.y / q.w;
        visible |= std::fabs(x) < 1.5f && std::fabs(y) < 1.5f;
        const float delta = std::max({std::fabs(x - p.x / p.w), std::fabs(y - p.y / p.w),
                                      std::fabs(p.w - q.w) / std::max(p.w, q.w)});
        if (!std::isfinite(delta)) return 1;
        worst = std::max(worst, delta);
    }
    return visible ? worst : 1;
}
}

GxPose gx_capture_pose(const uint32_t* xf, uint8_t prim, uint8_t flags, uint64_t material,
                       const uint8_t* pieces, uint32_t count) {
    GxPose pose;
    // Orthographic HUD, text and fullscreen movie planes follow the real game frame.
    if (xf[0x1026] != 0 || !count) return pose;
    uint64_t hash = 1469598103934665603ull;
    hash_word(hash, prim | (uint32_t(flags) << 8)); hash_word(hash, count);
    hash_word(hash, material); hash_word(hash, material >> 32);
    const auto f = [&](int i) { return std::bit_cast<float>(xf[i]); };
    const float sx = f(0x101a) < 0 ? -1 : 1, sy = f(0x101b) < 0 ? -1 : 1;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t n;
        std::memcpy(&n, pieces, 4); pieces += 4;
        hash_word(hash, n);
        const size_t start = pose.vertices.size();
        pose.vertices.resize(start + n);
        for (uint32_t v = 0; v < n; ++v, pieces += sizeof(GVtx)) {
            GVtx vertex;
            std::memcpy(&vertex, pieces, sizeof vertex);
            const int pm = vertex.mtx[0] * 4;
            const auto row = [&](int r) {
                const int m = pm + 4 * r;
                return vertex.pos[0] * f(m) + vertex.pos[1] * f(m+1) + vertex.pos[2] * f(m+2) + f(m+3);
            };
            const float x = row(0), y = row(1), z = row(2), w = -z;
            const float depth = (w * f(0x101f) + (f(0x1024) * z + f(0x1025)) * f(0x101c)) / 16777216.0f;
            pose.vertices[start + v] = {sx * (f(0x1020)*x + f(0x1021)*z),
                                        sy * (f(0x1022)*y + f(0x1023)*z), 2*depth - w, w};
            if (v == 0 || v == n/2 || v + 1 == n) {
                hash_word(hash, std::bit_cast<uint32_t>(vertex.tc[0][0]));
                hash_word(hash, std::bit_cast<uint32_t>(vertex.tc[0][1]));
            }
        }
    }
    pose.mesh = hash;
    return pose;
}

bool gx_match_poses(const std::vector<GxPose>& previous, std::vector<GxPose>& current) {
    std::unordered_multimap<uint64_t, size_t> candidates;
    for (size_t i = 0; i < previous.size(); ++i)
        if (!previous[i].vertices.empty()) candidates.emplace(previous[i].mesh, i);
    size_t perspective = 0, matched = 0;
    bool moving = false;
    for (auto& pose : current) {
        pose.previous = -1;
        if (pose.vertices.empty()) continue;
        ++perspective;
        auto [first, last] = candidates.equal_range(pose.mesh);
        auto best = last;
        float distance = 0.32f; // larger jumps snap, including teleports and cut cameras
        for (auto it = first; it != last; ++it) {
            float d = displacement(previous[it->second], pose);
            if (d < distance) { best = it; distance = d; }
        }
        if (best != last) {
            pose.previous = static_cast<int>(best->second);
            candidates.erase(best);
            ++matched;
            moving |= distance > 0.00003f;
        }
    }
    // A different room or camera can reuse a handful of materials.
    return moving && matched * 3 >= perspective;
}
