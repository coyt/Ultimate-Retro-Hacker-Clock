#pragma once

#include <stdint.h>

namespace dharma {
constexpr uint32_t SettleMs = 550;
// Native portrait coordinates. The six panel positions use slots 0..5.
// A standalone panel (slot -1) shows the complete scene.
void draw(uint32_t elapsedMs, uint32_t seed, int slot);
}
