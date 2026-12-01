#pragma once
#include <cstdint>
#include <vector>

struct GxClip { float x, y, z, w; };
struct GxPose {
    uint64_t mesh = 0;
    std::vector<GxClip> vertices;
    int previous = -1;
};
// Piece counts and vertices have the same packed layout as a VC_DRAW record.
GxPose gx_capture_pose(const uint32_t* xf, uint8_t prim, uint8_t flags, uint64_t material,
                       const uint8_t* pieces, uint32_t count);
bool gx_match_poses(const std::vector<GxPose>& previous, std::vector<GxPose>& current);
