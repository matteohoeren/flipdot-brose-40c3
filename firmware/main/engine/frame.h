#pragma once

#include <stddef.h>
#include <stdint.h>

namespace fd {

// A frame is the complete virtual display, packed column wise, LSB first:
//
//   index = x * height + y, byte = index / 8, bit = index % 8
//
// This is the format that goes over the wire (WebSocket, REST, RS485) and the
// format the flip-dot controller compares against its last state.
struct Frame {
    static constexpr int kHeight = 16;

    int width;
    uint8_t* bits;      // width * kHeight / 8 bytes
    size_t size;

    Frame(int w, uint8_t* storage) : width(w), bits(storage), size(bytesFor(w)) {}

    static constexpr size_t bytesFor(int w) { return (size_t) w * kHeight / 8; }

    inline bool inside(int x, int y) const {
        return x >= 0 && x < width && y >= 0 && y < kHeight;
    }

    inline bool get(int x, int y) const {
        if (!inside(x, y)) return false;
        size_t i = (size_t) x * kHeight + y;
        return (bits[i >> 3] >> (i & 7)) & 1;
    }

    inline void set(int x, int y, bool v) {
        if (!inside(x, y)) return;
        size_t i = (size_t) x * kHeight + y;
        if (v) bits[i >> 3] |= (uint8_t) (1 << (i & 7));
        else bits[i >> 3] &= (uint8_t) ~(1 << (i & 7));
    }

    inline void toggle(int x, int y) { set(x, y, !get(x, y)); }

    void clear() { for (size_t i = 0; i < size; i++) bits[i] = 0; }
    void fill() { for (size_t i = 0; i < size; i++) bits[i] = 0xFF; }
    void invert() { for (size_t i = 0; i < size; i++) bits[i] = ~bits[i]; }

    void copyFrom(const Frame& other) {
        int w = width < other.width ? width : other.width;
        for (int x = 0; x < w; x++) {
            for (int b = 0; b < kHeight / 8; b++) bits[x * 2 + b] = other.bits[x * 2 + b];
        }
    }

    // Shift everything left by one pixel and append `column` (bit y = row y).
    void scrollLeft(uint8_t column) {
        for (int x = 0; x + 1 < width; x++) {
            bits[x * 2] = bits[(x + 1) * 2];
            bits[x * 2 + 1] = bits[(x + 1) * 2 + 1];
        }
        bits[(width - 1) * 2] = column & 0xFF;
        bits[(width - 1) * 2 + 1] = (column >> 8) & 0xFF;
    }

    int population() const {
        int n = 0;
        for (size_t i = 0; i < size; i++) n += __builtin_popcount(bits[i]);
        return n;
    }
};

// Draw a line between two points with Bresenham.  Used by the terminal pen.
void drawLine(Frame& f, int x0, int y0, int x1, int y1, bool v);

}  // namespace fd
