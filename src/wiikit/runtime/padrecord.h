#pragma once
#include <cstdint>

// One GameCube port-1 SI reply per poll, after keyboard/pad mapping.
void gc_input_open(const char* disc_id, const char* replay_path, const char* record_path);
void gc_input_sample(uint32_t& high, uint32_t& low, bool advance_legacy);
