#include <esp_random.h>

#include "../layout.h"
#include "engine.h"

namespace fd {
namespace {

// A shared canvas: everybody draws on the same picture.  Also the target of
// the legacy binary protocol (show bitset, set pixel, scroll).
class CanvasMode : public Mode {
public:
    explicit CanvasMode(int width) : canvas_(width, storage_), cursorX_(width / 2) {}

    int tick(int64_t now, Frame& out) override {
        out.copyFrom(canvas_);
        // blinking cursor for terminal drawing, drawn inverted so it is
        // visible on both lit and dark pixels
        if (now < cursorVisible_ && ((now / kCursorBlinkUs) & 1) == 0) {
            out.set(cursorX_, cursorY_, !canvas_.get(cursorX_, cursorY_));
        }
        return now < cursorVisible_ ? kCursorBlinkUs / 2 : kIdlePoll;
    }

    void handle(const Event& e, int64_t now) override {
        switch (e.type) {
            case Event::Pixel:
                canvas_.set(e.a, e.b, e.c != 0);
                break;

            case Event::CanvasAction:
                switch (e.a) {
                    case Event::CanvasClear: canvas_.clear(); break;
                    case Event::CanvasFill: canvas_.fill(); break;
                    case Event::CanvasInvert: canvas_.invert(); break;
                    case Event::CanvasRandom: randomize(); break;
                }
                break;

            case Event::LegacyFrame: {
                BitArray* bits = (BitArray*) e.ptr;
                uint8_t buffer[layout::kMaxFrameBytes];
                bits->copy_to(buffer, sizeof(buffer));
                delete bits;
                // a legacy client describes this board's modules, which sit
                // at the board's position in the virtual display
                int offset = (layout::address() - 1) * layout::boardWidth();
                for (int x = 0; x < layout::boardWidth() && offset + x < canvas_.width; x++) {
                    for (int b = 0; b < Frame::kHeight / 8; b++) {
                        canvas_.bits[(offset + x) * 2 + b] = buffer[x * 2 + b];
                    }
                }
                break;
            }

            case Event::LegacyScroll: {
                std::vector<uint16_t>* data = (std::vector<uint16_t>*) e.ptr;
                uint16_t column = 0;
                for (size_t g = 0; g < data->size() && g < Frame::kHeight / 8; g++) {
                    uint16_t entry = (*data)[g];
                    uint8_t mask = entry >> 8;
                    uint8_t value = entry & 0xFF;
                    column = (uint16_t) ((column & ~(mask << (8 * g))) | (value << (8 * g)));
                }
                delete data;
                canvas_.scrollLeft((uint8_t) column);
                break;
            }

            case Event::Pen:
                penDown_ = e.a != 0;
                cursorVisible_ = now + kCursorTimeout;
                break;

            case Event::Move: {
                int nx = cursorX_ + e.a;
                int ny = cursorY_ + e.b;
                if (nx < 0) nx = 0;
                if (ny < 0) ny = 0;
                if (nx >= canvas_.width) nx = canvas_.width - 1;
                if (ny >= Frame::kHeight) ny = Frame::kHeight - 1;
                if (penDown_) drawLine(canvas_, cursorX_, cursorY_, nx, ny, true);
                cursorX_ = nx;
                cursorY_ = ny;
                cursorVisible_ = now + kCursorTimeout;
                break;
            }

            case Event::CursorTo:
                cursorX_ = std::min(std::max(e.a, 0), canvas_.width - 1);
                cursorY_ = std::min(std::max(e.b, 0), Frame::kHeight - 1);
                cursorVisible_ = now + kCursorTimeout;
                break;

            default:
                break;
        }
    }

private:
    static constexpr int64_t kCursorBlinkUs = 500000;
    static constexpr int64_t kCursorTimeout = 10000000;
    static constexpr int kIdlePoll = 200000;

    void randomize() {
        for (size_t i = 0; i < canvas_.size; i++) canvas_.bits[i] = (uint8_t) esp_random();
    }

    uint8_t storage_[layout::kMaxFrameBytes];
    Frame canvas_;
    int cursorX_ = 0;
    int cursorY_ = Frame::kHeight / 2;
    bool penDown_ = false;
    int64_t cursorVisible_ = 0;
};

}  // namespace

Mode* createCanvasMode(int width) {
    return new CanvasMode(width);
}

}  // namespace fd
