#pragma once

#include <stdint.h>

class WS2812Buffer;

namespace fd::leds {

void init(WS2812Buffer* buffer);

// All LEDs to one colour (r, g, b in 0..255).
void setColor(int r, int g, int b);
void getColor(int& r, int& g, int& b);

// Fade mode: 0 immediate, 1-3 linear slow/medium/quick, 4-6 slide slow/medium/quick.
void setFade(int mode);
int getFade();
int parseFade(const char* name);     // -1 if unknown
const char* fadeName(int mode);

}  // namespace fd::leds
