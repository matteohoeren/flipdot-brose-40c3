#include "leds.h"

#include <string.h>

#include "buffers/ws2812buffer.h"
#include "controllers/ws2812controller.h"
#include "classes.h"


namespace fd::leds {

namespace {

// the LED controller numbers its modes from 1
constexpr WS2812Controller::TransitionMode kModes[] = {
    WS2812Controller::IMMEDIATE,
    WS2812Controller::LINEAR_SLOW,
    WS2812Controller::LINEAR_MEDIUM,
    WS2812Controller::LINEAR_QUICK,
    WS2812Controller::SLIDE_SLOW,
    WS2812Controller::SLIDE_MEDIUM,
    WS2812Controller::SLIDE_QUICK,
};
constexpr const char* kNames[] = {
    "immediate",
    "linear-slow", "linear-medium", "linear-quick",
    "slide-slow", "slide-medium", "slide-quick",
};

int fade = 1;
int lastColor[3] = {0, 0, 0};

}  // namespace

void init(WS2812Buffer* buffer) {
    if (buffer == nullptr) return;
    buffer->setTransitionMode(kModes[fade]);
}

void setColor(int r, int g, int b) {
    lastColor[0] = r;
    lastColor[1] = g;
    lastColor[2] = b;
    if (ledBuffer == nullptr) return;
    // color_t is {blue, red, green, padding}
    color_t c = {{(uint8_t) b, (uint8_t) r, (uint8_t) g, 0xFF}};
    ledBuffer->setAllLedsToSameColor(c);
}

void getColor(int& r, int& g, int& b) {
    r = lastColor[0];
    g = lastColor[1];
    b = lastColor[2];
}

void setFade(int mode) {
    if (mode < 0 || mode > 6 || ledBuffer == nullptr) return;
    fade = mode;
    ledBuffer->setTransitionMode(kModes[mode]);
}

int getFade() {
    return fade;
}

int parseFade(const char* name) {
    if (name == nullptr || !*name) return -1;
    for (int i = 0; i < 7; i++) {
        if (!strcasecmp(name, kNames[i])) return i;
    }
    return -1;
}

const char* fadeName(int mode) {
    return mode >= 0 && mode <= 6 ? kNames[mode] : "?";
}

}  // namespace fd::leds
