#include "../../engine/mode.h"
#include "../../engine/engine.h"
#include "../../gfx/text.h"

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

    void enter(int64_t now, ModeId previous) override {
        // the ticker shows a message somebody sent; switching to it from
        // another mode shows the default text instead.  At boot there is no
        // previous mode, and the message is the boot message.
        if (previous != kNoMode && previous != id()) settings.setTickerText("");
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
        if (e.type != Event::SetText || !e.text) return;
        text::sanitize(e.text, message_, sizeof(message_));
        if (message_[0] == 0) copyDefault();
        measure();
        start_ = now + kLead;
    }

    // `text <message>` (also `ticker <message>`): shows the message right away.
    bool yields() const override { return true; }
    const char* const* textCommands() const override {
        static const char* const words[] = {"text", "ticker", nullptr};
        return words;
    }
    const char* const* websocketTypes() const override {
        static const char* const types[] = {"text", nullptr};
        return types;
    }
    const char* help() const override { return "text <message>"; }

    std::string command(const std::vector<std::string>& args, const Session& from) const override {
        (void) from;
        if (args.size() < 2) return "ERR: text <message>\n";
        // the mode event goes first so the ticker receives the text
        if (!engine.setMode(id()) || !engine.setText(join(args, 1).c_str())) return "ERR: busy\n";
        return "ticker set\n";
    }

    void websocket(cJSON* json, const Session& from) const override {
        (void) from;
        cJSON* text = cJSON_GetObjectItemCaseSensitive(json, "text");
        if (!cJSON_IsString(text)) return;
        // the mode event goes first so the ticker receives the text
        engine.setMode(id());
        engine.setText(text->valuestring);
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

REGISTER_MODE(TickerMode, ticker, 10)

}  // namespace fd
