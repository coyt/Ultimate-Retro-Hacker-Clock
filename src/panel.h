#pragma once

#include <stdint.h>
#include <time.h>

namespace panel {
constexpr int Width = 128;
constexpr int Height = 256;

// Call begin once and service from the cooperative loop, including during setup.
void begin();
void service();

// Portrait monochrome drawing surface. Draw a complete frame, then present().
void clear();
void present();
void pixel(int x, int y);
void line(int x1, int y1, int x2, int y2);
void rect(int x, int y, int w, int h);
void fill(int x, int y, int w, int h);
void text(int x, int y, const char* s, int scale = 1);
void centered(int y, const char* s, int scale = 1);

void setupScreen(const char* ap, const char* ip, const char* password = nullptr);
// slot -1 is a complete standalone clock, 0..5 select a digit of HHMMSS.
void clock(const tm* local, int slot, uint8_t font, bool hour12 = false);
void matrix(uint32_t elapsedMs);
void wargames(uint32_t elapsedMs);
void life(uint32_t elapsedMs);
}
