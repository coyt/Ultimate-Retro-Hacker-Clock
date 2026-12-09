#pragma once
#include <stdint.h>

namespace wopr_command {
// Slots 0..5 share a synchronized exercise. A standalone unit uses slot -1.
// A zero duration repeats the exercise until the scene changes.
void draw(uint32_t elapsedMs, uint32_t seed, int slot, uint32_t durationMs = 0);
}
