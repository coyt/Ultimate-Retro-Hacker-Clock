#pragma once

#include <Arduino.h>

namespace live_gallery {
void configure(const String& origin, bool enabled);
bool draw(uint32_t elapsedMs, uint32_t sceneSeed);
const char* status();
}
