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
    if (!count) return pose;
    // Orthographic planes (menus, the map, the HUD and its text) are posed as perspective geometry is,
    // in the clip space the vertex shader produces. A plane matches only a plane.
    const bool flat = xf[0x1026] != 0;
    pose.flat = flat;
    pose.material = material;
    uint64_t hash = 1469598103934665603ull;
    hash_word(hash, prim | (uint32_t(flags) << 8) | (flat ? 1u << 16 : 0)); hash_word(hash, count);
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
            const float x = row(0), y = row(1), z = row(2), w = flat ? 1 : -z;
            const float depth = (w * f(0x101f) + (f(0x1024) * z + f(0x1025)) * f(0x101c)) / 16777216.0f;
            pose.vertices[start + v] = {sx * (f(0x1020)*x + (flat ? f(0x1021) : f(0x1021)*z)),
                                        sy * (f(0x1022)*y + (flat ? f(0x1023) : f(0x1023)*z)), 2*depth - w, w};
            if (v == 0 || v == n/2 || v + 1 == n) {
                hash_word(hash, std::bit_cast<uint32_t>(vertex.tc[0][0]));
                hash_word(hash, std::bit_cast<uint32_t>(vertex.tc[0][1]));
            }
        }
    }
    pose.mesh = hash;
    return pose;
}

namespace {
// Planes drawn one after another from the same textures are a line of text, or the pieces of one
// panel. A letter also appears in other words, so such a run moves as a whole or not at all: it
// matches only a run of the same planes in the same order.
struct Run { size_t first, count; uint64_t planes; };
std::vector<Run> runs_of(const std::vector<GxPose>& poses, std::vector<char>& member) {
    std::vector<Run> runs;
    member.assign(poses.size(), 0);
    for (size_t i = 0; i < poses.size();) {
        size_t j = i + 1;
        if (poses[i].flat && !poses[i].vertices.empty())
            while (j < poses.size() && poses[j].flat && !poses[j].vertices.empty() && poses[j].material == poses[i].material) ++j;
        if (j - i >= 2) {
            uint64_t planes = 1469598103934665603ull;
            for (size_t k = i; k < j; ++k) {
                hash_word(planes, uint32_t(poses[k].mesh)); hash_word(planes, uint32_t(poses[k].mesh >> 32));
                member[k] = 1;
            }
            runs.push_back({i, j - i, planes});
        }
        i = j;
    }
    return runs;
}
}

bool gx_match_poses(const std::vector<GxPose>& previous, std::vector<GxPose>& current) {
    std::vector<char> previous_member, current_member;
    const auto previous_runs = runs_of(previous, previous_member);
    const auto current_runs = runs_of(current, current_member);
    std::unordered_multimap<uint64_t, size_t> candidates;
    for (size_t i = 0; i < previous.size(); ++i)
        if (!previous[i].vertices.empty() && !previous_member[i]) candidates.emplace(previous[i].mesh, i);
    // Counted apart: the scene's geometry [0] and the planes over it [1].
    size_t posed[2]{}, matched[2]{};
    bool moving[2]{};
    for (auto& pose : current) pose.previous = -1;
    std::unordered_multimap<uint64_t, size_t> run_candidates;
    for (size_t i = 0; i < previous_runs.size(); ++i) run_candidates.emplace(previous_runs[i].planes, i);
    for (const Run& run : current_runs) {
        auto [first, last] = run_candidates.equal_range(run.planes);
        auto best = last;
        float distance = 0.32f;
        for (auto it = first; it != last; ++it) {
            const Run& old = previous_runs[it->second];
            if (old.count != run.count) continue;
            float d = 0;
            for (size_t k = 0; k < run.count && d < distance; ++k)
                d = std::max(d, displacement(previous[old.first + k], current[run.first + k]));
            if (d < distance) { best = it; distance = d; }
        }
        if (best == last) continue;
        const Run& old = previous_runs[best->second];
        for (size_t k = 0; k < run.count; ++k) current[run.first + k].previous = static_cast<int>(old.first + k);
        run_candidates.erase(best);
        matched[1] += run.count;
        moving[1] |= distance > 0.00003f;
    }
    for (size_t index = 0; index < current.size(); ++index) {
        auto& pose = current[index];
        if (pose.vertices.empty()) continue;
        ++posed[pose.flat];
        if (current_member[index]) continue;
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
            ++matched[pose.flat];
            moving[pose.flat] |= distance > 0.00003f;
        }
    }
    // A different room or camera can reuse a handful of materials, and a different menu a handful
    // of panels. Each kind moves only when most of it is found again; the other follows the game frame.
    bool found[2], any = false;
    for (int kind = 0; kind < 2; ++kind) {
        found[kind] = matched[kind] * 3 >= posed[kind];
        any |= found[kind] && moving[kind];
    }
    if (!any) return false;
    for (auto& pose : current)
        if (pose.previous >= 0 && !found[pose.flat]) pose.previous = -1;
    return true;
}
