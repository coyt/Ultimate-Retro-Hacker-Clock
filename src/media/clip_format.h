#pragma once

#include <stdint.h>
#include <stddef.h>

namespace clip_format {
constexpr size_t headerBytes = 16;
constexpr size_t maxBytes = 2 * 1024 * 1024;
struct Geometry {
    uint16_t width = 0, height = 0, frames = 0, period = 0;
    constexpr size_t stride() const { return (width+7)/8; }
    constexpr size_t size() const { return stride() * height * frames; }
    constexpr size_t frameOffset(uint32_t ms) const {
        return size_t((ms/period) % frames) * stride() * height;
    }
};
struct BufferedClip : Geometry {
    uint8_t* pixels = nullptr;
};
// Called while holding the gallery lock for a shared slot. The caller frees
// the returned buffer after releasing the lock.
constexpr BufferedClip exchange(BufferedClip& slot, BufferedClip replacement = {}) {
    BufferedClip previous = slot;
    slot = replacement;
    return previous;
}
constexpr uint16_t le16(const uint8_t* p) {
    return uint16_t(p[0]) | uint16_t(uint16_t(p[1]) << 8);
}
constexpr uint32_t le32(const uint8_t* p) {
    return uint32_t(le16(p)) | (uint32_t(le16(p+2)) << 16);
}
constexpr bool decode(const uint8_t* header, size_t bytes, int64_t httpLength, Geometry& out) {
    if (bytes < headerBytes || httpLength < int64_t(headerBytes+1) ||
        httpLength > int64_t(headerBytes+maxBytes) || header[0] != 'V' || header[1] != 'F' ||
        header[2] != 'D' || header[3] != '2') return false;
    Geometry g{le16(header+4), le16(header+6), le16(header+8), le16(header+10)};
    if (!g.width || g.width > 128 || !g.height || g.height > 256 ||
        g.frames < 2 || g.frames > 240 || g.period < 33 || g.period > 2000 ||
        g.size() != le32(header+12) || g.size()+headerBytes != size_t(httpLength)) return false;
    out = g;
    return true;
}
// A read may return less than requested. Incomplete or timed-out streams are
// rejected before ownership can transfer to the display thread.
template <typename Read, typename TimedOut>
constexpr bool readFully(uint8_t* dest, size_t remaining, Read read, TimedOut timedOut) {
    while (remaining && !timedOut()) {
        const int step = int(remaining > 4096 ? 4096 : remaining);
        int got = read(dest, step);
        if (got <= 0 || got > step) return false;
        dest += got;
        remaining -= got;
    }
    return remaining == 0;
}
constexpr bool lit(const uint8_t* frame, size_t stride, int x, int y) {
    return frame[y*stride+x/8] & (0x80 >> (x&7));
}
}
