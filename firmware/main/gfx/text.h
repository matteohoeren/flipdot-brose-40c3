#pragma once

#include <stdint.h>

#include "../layout.h"
#include "fonts.h"
#include "../engine/frame.h"

// Text on the panel, after Rainer Radow's wwFlip font strategy:
//
//  * fonts are jump tables: for every ASCII character they say where its
//    pixel image starts and how wide it is, or that it is missing.  Missing
//    characters are skipped, so any text may be sent to any font,
//  * the blank column between characters is not stored but added when
//    drawing (`space`, default 1 dot),
//  * coordinates are signed and anything outside the frame is clipped, so
//    scrolling text simply starts right of the frame or ends left of it,
//  * the 7 dot fonts fit on every module and allow two lines on our 16 dot
//    modules; the 16 dot font fills a module.
namespace fd {
namespace text {

// The fonts, see fonts.h.
const Font& flip7();        // Jersey 10, 7 dots, variable width, ASCII + umlauts
const Font& flip16();       // Jersey 15, 16 dots, variable width
const Font& digits6();      // fixed width digits and colon, 6 dots high
const Font& digits10();     // fixed width digits and colon, 10 dots high

// The big font if `width` can show enough of it, otherwise the 7 dot font.
const Font& pick(int width);

// The glyph of a code point, or nullptr if the font has none.
const Glyph* glyph(const Font& font, uint32_t code);

// Width of `s` in dots when drawn with `font`.
int width(const Font& font, const char* s, uint8_t space = 1);

// Draws `s` with its top left corner at x/y and returns the x right of the
// text, spacing behind the last character included (so `width()` + `space`).
// Text outside the frame is clipped, unknown characters skipped.
int draw(Frame& frame, const Font& font, int x, int y, const char* s, uint8_t space = 1);

// One digit (0..9) of a font, e.g. the fixed width digit sets.
int drawDigit(Frame& frame, const Font& font, int x, int y, int digit);

// Draws `s` centred horizontally; `y` as for draw().
int drawCentred(Frame& frame, const Font& font, int y, const char* s, uint8_t space = 1);

// Copies `src` to `dst`, dropping control characters and replacing what no
// font can show by '?'.  `dst` is null terminated and at most `len` long.
void sanitize(const char* src, char* dst, size_t len);

// True if the font has an image for the character.
inline bool has(const Font& font, uint32_t code) {
    const Glyph* g = glyph(font, code);
    return g != nullptr && g->width > 0;
}

}  // namespace text
}  // namespace fd
