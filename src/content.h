#pragma once

#include <stdint.h>
struct ShowSettings;

namespace content {
void begin();
void tick(const ShowSettings& show, uint16_t slotMask);
const char* galleryStatus();
void ticker(uint32_t sceneMs, uint8_t slot, bool crypto = false);
void gallery(uint32_t sceneMs, uint32_t sceneSeed);
void weather(uint32_t sceneMs);
void news(uint32_t sceneMs, uint8_t slot);
}
