#include "engine.h"
#include "../gfx/text.h"

namespace fd {
namespace {

// Scrolls a message from right to left, one pixel at a time, and repeats.
// The step rate is limited by the flip speed in practice: every step flips
// all lit pixels of the text, which takes a while on a real panel.
//
// The font follows the size of the display: the 16 dot font on three or more
// modules, the 7 dot font on smaller ones.
class TickerMode : public Mode {
public:
    explicit TickerMode(int width) : width_(width) {}

    void enter(int64_t now) override {
        start_ = now + kLead;
        measure();
    }

    int tick(int64_t now, Frame& out) override {
        if (message_[0] == 0) copyDefault();
        const text::Font& font = text::pick(width_);
        int64_t elapsed = now - start_;
        if (elapsed > 0) {
            int offset = (int) (elapsed / kStepUs);
            int x = width_ - offset;
            if (x + textWidth_ < 0) {
                // fully scrolled out: pause, then start over
                start_ = now + kPause;
            } else {
                text::draw(out, font, x, (Frame::kHeight - font.height) / 2, message_);
            }
        }
        // wake up for the next pixel step (or the end of a pause)
        int64_t next = start_ + ((elapsed > 0 ? elapsed / kStepUs : 0) + 1) * kStepUs;
        int64_t wait = next - now;
        if (wait < 1000) wait = 1000;
        return (int) wait;
    }

    void handle(const Event& e, int64_t now) override {
        if (e.type == Event::SetText && e.text) {
            text::sanitize(e.text, message_, sizeof(message_));
            if (message_[0] == 0) copyDefault();
            measure();
            start_ = now + kLead;
        }
    }

private:
    static constexpr int64_t kStepUs = 40000;   // 25 px/s requested
    static constexpr int64_t kLead = 500000;
    static constexpr int64_t kPause = 2000000;

    void copyDefault() {
        settings.getTickerText(message_, sizeof(message_));
        if (message_[0] == 0) copyText("FLIPDOT");
        measure();
    }

    void copyText(const char* text) {
        strncpy(message_, text, sizeof(message_) - 1);
        message_[sizeof(message_) - 1] = 0;
    }

    void measure() {
        textWidth_ = text::width(text::pick(width_), message_);
    }

    int width_;
    char message_[161] = "";
    int textWidth_ = 0;
    int64_t start_ = 0;
};

}  // namespace

Mode* createTickerMode(int width) {
    return new TickerMode(width);
}

}  // namespace fd
