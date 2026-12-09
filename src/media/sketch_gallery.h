#pragma once
#include <stdint.h>

namespace sketch_gallery {
// Draw the latest completed frame for this scene on the portrait panel.
bool draw(uint32_t elapsedMs, uint32_t seed);
}
