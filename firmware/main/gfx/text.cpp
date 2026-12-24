#include "text.h"

#include <string.h>

namespace fd {
namespace text {

namespace {

// Decodes one UTF-8 sequence.  Returns the code point and advances `s`.
uint32_t decode(const char*& s) {
    uint8_t c = (uint8_t) *s++;
    if (c < 0x80) return c;
    int extra;
    uint32_t cp;
    if ((c & 0xE0) == 0xC0) { extra = 1; cp = c & 0x1F; }
    else if ((c & 0xF0) == 0xE0) { extra = 2; cp = c & 0x0F; }
    else if ((c & 0xF8) == 0xF0) { extra = 3; cp = c & 0x07; }
    else return 0xFFFD;

    for (int i = 0; i < extra; i++) {
        uint8_t cc = (uint8_t) *s;
        if ((cc & 0xC0) != 0x80) break;
        s++;
        cp = (cp << 6) | (cc & 0x3F);
    }
    return cp;
}

// A blank is three dots wide plus the character spacing.
constexpr int kSpaceWidth = 3;

int advance(const Font& font, uint32_t cp, uint8_t space) {
    if (cp == ' ') return kSpaceWidth + space;
    const Glyph* g = glyph(font, cp);
    return g ? g->width + space : 0;
}

}  // namespace

const Font& flip7() { return kFLIP7; }
const Font& flip16() { return kFLIP16; }
const Font& digits6() { return kDIGITS6; }
const Font& digits10() { return kDIGITS10; }

const Font& pick(int width) {
    // below three modules the 16 dot font shows only four or five letters
    // at a time, the 7 dot font is easier to read there
    return width >= 3 * layout::kModuleWidth ? flip16() : flip7();
}

const Glyph* glyph(const Font& font, uint32_t code) {
    if (code >= 32 && code < 32u + font.asciiCount) {
        return &font.ascii[code - 32];
    }
    for (int i = 0; i < font.extraCount; i++) {
        if (font.extra[i].code == code) return &font.extra[i].glyph;
    }
    return nullptr;
}

int width(const Font& font, const char* s, uint8_t space) {
    int w = 0;
    while (*s) {
        w += advance(font, decode(s), space);
    }
    // no spacing behind the last character
    return w > 0 ? w - space : 0;
}

int draw(Frame& frame, const Font& font, int x, int y, const char* s, uint8_t space) {
    const int right = frame.width;
    while (*s) {
        uint32_t cp = decode(s);
        int adv = advance(font, cp, space);
        if (x >= right) return x;   // nothing of the rest can be visible
        const Glyph* g = cp == ' ' ? nullptr : glyph(font, cp);
        if (g && g->width) {
            for (int c = 0; c < g->width; c++) {
                int px = x + c;
                if (px >= 0 && px < right) {
                    uint16_t bits = font.columns[g->offset + c];
                    for (int row = 0; row < font.height; row++) {
                        if (bits & (1 << row)) frame.set(px, y + row, true);
                    }
                }
            }
        }
        x += adv;
    }
    return x;
}

int drawDigit(Frame& frame, const Font& font, int x, int y, int digit) {
    char text[2] = {(char) ('0' + (digit % 10)), 0};
    return draw(frame, font, x, y, text, 0);
}

int drawCentred(Frame& frame, const Font& font, int y, const char* s, uint8_t space) {
    return draw(frame, font, (frame.width - width(font, s, space)) / 2, y, s, space);
}

void sanitize(const char* src, char* dst, size_t len) {
    size_t o = 0;
    if (len == 0) return;
    while (*src && o + 4 < len) {
        const char* before = src;
        uint32_t cp = decode(src);
        if (cp < 32) continue;   // drop control characters
        // a space has no glyph (it is only the gap between characters) but is always allowed
        if (cp != ' ' && !has(flip7(), cp)) cp = '?';
        size_t n = src - before;
        if (cp == '?') {
            dst[o++] = '?';
        } else {
            memcpy(dst + o, before, n);
            o += n;
        }
    }
    dst[o] = 0;
}

}  // namespace text
}  // namespace fd
