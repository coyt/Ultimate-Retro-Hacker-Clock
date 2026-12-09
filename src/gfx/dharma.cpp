#include "dharma.h"
#include "../panel.h"

namespace {
#include "dharma_masks.inc"

constexpr int artworkWidth = 128;
constexpr int artworkHeight = 208;

bool ink(const Sprite& s, int x, int y) {
    x -= s.left;
    y -= s.top;
    if (unsigned(x) >= s.width || unsigned(y) >= s.height) return false;
    const int stride = (s.width + 7) >> 3;
    return (s.bits[y * stride + (x >> 3)] & (0x80 >> (x & 7))) != 0;
}

// The last two cards have black signs on the prop's red backing. Sparse
// unlit dots create a distinct phosphor tone on the monochrome hardware.
bool flap(unsigned slot, int x, int y, bool sign, bool phosphorDot) {
    constexpr int left = 4, right = 123, top = 5, bottom = 202;
    if (x < left || x > right || y < top || y > bottom) return false;
    if ((x < left + 3 || x > right - 3) && (y < top + 3 || y > bottom - 3)) return false;
    if (x == left || x == right || y == top || y == bottom)
        return y < 101 || y > 106;
    if (y == 103 || y == 104) return false;
    if ((x <= 9 || x >= 118) && y >= 97 && y <= 111)
        return x == 7 || x == 120;
    if (slot < 4) return sign;
    return !sign && phosphorDot;
}

// A short mechanical movement across the hinge leaves the signs legible at
// entry. The final tableau stays still for as long as the master holds it.
int displacement(unsigned slot, uint32_t t, uint32_t seed) {
    if (slot == 0 || t >= dharma::SettleMs) return 0;
    const unsigned start = (slot - 1) * 45 + ((seed >> (4 * slot)) & 15);
    if (t < start) return 0;
    const unsigned motion = t - start;
    return motion < 70 ? -4 : motion < 145 ? 2 : 0;
}

void card(unsigned slot, int left, int top, int width, int height, uint32_t t, uint32_t seed) {
    const Sprite& sprite = symbols[slot];
    const int shift = displacement(slot, t, seed);
    const bool miniature = width < artworkWidth;
    for (int y = 0; y < height; ++y) {
        const int sy = y * artworkHeight / height;
        const int gy = sy + (sy < 104 ? shift : -shift);
        for (int x = 0; x < width; ++x) {
            const int sx = x * artworkWidth / width;
            bool sign = ink(sprite, sx, gy);
            if (miniature) {
                // Preserve thin outlines and the jackal eye in the overview.
                sign = sign || ink(sprite, sx+1, gy) || ink(sprite, sx, gy+1);
            }
            const bool lit = slot == 0 ? sign : flap(slot, sx, sy, sign, ((x ^ y) & 1) == 0);
            if (lit) panel::pixel(left + x, top + y);
        }
    }
}
}

void dharma::draw(uint32_t elapsedMs, uint32_t seed, int slot) {
    panel::clear();
    if (slot >= 0 && slot < 6) {
        card(unsigned(slot), 0, (panel::Height-artworkHeight)/2, artworkWidth, artworkHeight, elapsedMs, seed);
        return;
    }
    // Reading order matches the clock array, across each row and down.
    for (int i = 0; i < 6; ++i)
        card(i, 6 + 62 * (i % 2), 3 + 84 * (i / 2), 52, 82, elapsedMs, seed);
}
