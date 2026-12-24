#include <algorithm>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>

#include <esp_random.h>
#include <esp_timer.h>

#include "../../engine/engine.h"
#include "../../engine/mode.h"
#include "../../gfx/text.h"
#include "../../layout.h"
#include "../../libs/clock.h"

namespace fd {
namespace {

// What the interfaces show about the running clock.
struct ClockStatus {
    bool hours12 = false;
    int delay = 40;          // ms between two flap steps
    int direction = 0;       // 0 = up, 1 = down
    bool synced = false;     // the board knows the time
};

// What an Event::Mode asks of this mode (`b`): which option `c` sets.
enum ClockOption { Hours12 = 0, Delay, Direction };

constexpr int kCards = 11;         // 0..9 plus a blank card
constexpr int kBlank = 10;
constexpr int kMaxDigits = 6;
constexpr int kDefaultDelay = 40;  // ms per card
constexpr int kMinDelay = 10;
constexpr int kMaxDelay = 250;
constexpr int kIdleTickUs = 200000;
constexpr int kMaxGap = 10;        // dots between two digits on wide displays

// The published status while this mode runs, or the defaults otherwise.
ClockStatus published(ModeId id) {
    ClockStatus s;
    Status st = engine.getStatus();
    if (st.mode == id && st.detailLen == sizeof(ClockStatus)) memcpy(&s, st.detail, sizeof(s));
    return s;
}

// `clock` without arguments: the settings in one line
std::string statusText(ModeId id) {
    ClockStatus c = published(id);
    char buffer[96];
    snprintf(buffer, sizeof(buffer), "clock %s, %d ms per card, turning %s%s\n", c.hours12 ? "12h" : "24h",
             c.delay, c.direction ? "down" : "up", c.synced ? "" : ", time not synchronised");
    return buffer;
}

// A split-flap clock ("Fallblattuhr"): every digit is a flap that turns
// through the cards between the old and the new value, one card per step.
// All changing digits turn at once and stop when they reach their value, so
// a minute change is a short flicker and the hour turns a little longer.
//
// The layout follows the size of the display:
//   1 module         HH:MM      in the 6 dot digits
//   2..5 modules     HH:MM      in the 10 dot digits, AM/PM in 12 hour mode
//   6..8 modules     HH:MM:SS   in the 10 dot digits
// Until the time is synchronised the display shows --:--.
class ClockMode : public Mode {
public:
    explicit ClockMode(int width) : width_(width) {
        const bool big = width >= 2 * layout::kModuleWidth;
        seconds_ = width >= 6 * layout::kModuleWidth;
        digits_ = seconds_ ? 6 : 4;
        font_ = big ? &text::digits10() : &text::digits6();
        cell_ = text::glyph(*font_, '0')->width;
        // spread the digits over about two thirds of the display
        int n = digits_ + (seconds_ ? 2 : 1);
        int gap = (width * 2 / 3 - n * cell_) / (n - 1);
        gap_ = gap < 0 ? 0 : gap > kMaxGap ? kMaxGap : gap;
        timeWidth_ = n * cell_ + (n - 1) * gap_ + (seconds_ ? 2 : 1);
        ampm_ = big;
        ampmWidth_ = ampm_ ? text::width(text::flip7(), "PM") + 3 : 0;
    }

    void enter(int64_t now, ModeId previous) override {
        (void) previous;
        lastStep_ = now;
        lastSecond_ = -1;
        synced_ = clock::synced();
        // the flaps start on random cards and turn to the time
        for (int i = 0; i < kMaxDigits; i++) {
            shown_[i] = (int) (esp_random() % kCards);
            target_[i] = shown_[i];
        }
        if (synced_) readTime(time(nullptr));
    }

    int tick(int64_t now, Frame& out) override {
        bool synced = clock::synced();
        if (synced != synced_) {
            synced_ = synced;
            lastSecond_ = -1;
        }
        if (synced) {
            time_t t = time(nullptr);
            if ((int) t != lastSecond_) {
                lastSecond_ = (int) t;
                readTime(t);
            }
        }

        int waitUs = kIdleTickUs;
        if (synced_ && turning()) {
            int64_t since = now - lastStep_;
            if (since >= (int64_t) delay_ * 1000) {
                lastStep_ = now;
                turn();
                since = 0;
            }
            int64_t left = (int64_t) delay_ * 1000 - since;
            if (left < 1000) left = 1000;
            if (left < waitUs) waitUs = (int) left;
        }
        draw(out);
        return waitUs;
    }

    void handle(const Event& e, int64_t now) override {
        (void) now;
        if (e.type != Event::Mode) return;
        switch ((ClockOption) e.b) {
            case Hours12:
                hours12_ = e.c != 0;
                lastSecond_ = -1;
                break;
            case Delay:
                delay_ = e.c < kMinDelay ? kMinDelay : e.c > kMaxDelay ? kMaxDelay : e.c;
                break;
            case Direction:
                direction_ = e.c ? 1 : 0;
                break;
            default:
                break;
        }
    }

    bool hasStatus() const override { return true; }

    size_t writeStatus(uint8_t* out, size_t cap) const override {
        if (cap < sizeof(ClockStatus)) return 0;
        ClockStatus s;
        s.hours12 = hours12_;
        s.delay = delay_;
        s.direction = direction_;
        s.synced = synced_;
        memcpy(out, &s, sizeof(s));
        return sizeof(s);
    }

    // ---- interfaces: clock ... ----

    const char* const* textCommands() const override {
        static const char* const words[] = {"clock", nullptr};
        return words;
    }

    const char* const* websocketTypes() const override {
        static const char* const types[] = {"clock", nullptr};
        return types;
    }

    const char* help() const override {
        return "clock 12h|24h   clock delay <10-250 ms>   clock up|down";
    }

    std::string command(const std::vector<std::string>& args, const Session& from) const override {
        (void) from;
        if (args.size() < 2) return statusText(id());
        std::string action = lower(args[1]);
        Event e{};
        e.type = Event::Mode;
        e.a = id();
        e.b = Delay;
        int value;
        if (action == "12h" || action == "24h") {
            e.b = Hours12;
            e.c = action == "12h" ? 1 : 0;
        } else if (action == "delay") {
            if (!argNo(args, 2, value) || value < 10 || value > 250) return "ERR: clock delay <10-250 ms>\n";
            e.c = value;
        } else if (action == "up" || action == "down") {
            e.b = Direction;
            e.c = action == "down" ? 1 : 0;
        } else {
            return statusText(id());
        }
        if (!engine.post(e)) return "ERR: busy\n";
        engine.setMode(id());
        return "ok\n";
    }

    void websocket(cJSON* json, const Session& from) const override {
        (void) from;
        cJSON* options = cJSON_GetObjectItemCaseSensitive(json, "options");
        if (!cJSON_IsObject(options)) return;
        cJSON* hours12 = cJSON_GetObjectItemCaseSensitive(options, "hours12");
        cJSON* delay = cJSON_GetObjectItemCaseSensitive(options, "delay");
        cJSON* direction = cJSON_GetObjectItemCaseSensitive(options, "direction");
        Event e{};
        e.type = Event::Mode;
        e.a = id();
        if (cJSON_IsBool(hours12)) {
            e.b = Hours12;
            e.c = cJSON_IsTrue(hours12) ? 1 : 0;
            engine.post(e);
        }
        if (cJSON_IsNumber(delay)) {
            e.b = Delay;
            e.c = std::min(250, std::max(10, delay->valueint));
            engine.post(e);
        }
        if (cJSON_IsString(direction)) {
            e.b = Direction;
            e.c = !strcasecmp(direction->valuestring, "down") ? 1 : 0;
            engine.post(e);
        }
    }

    void statusJson(cJSON* state, const uint8_t* status, size_t len) const override {
        ClockStatus s;
        if (len == sizeof(ClockStatus)) memcpy(&s, status, sizeof(s));
        cJSON* clock = cJSON_AddObjectToObject(state, "clock");
        cJSON_AddBoolToObject(clock, "hours12", s.hours12);
        cJSON_AddNumberToObject(clock, "delay", s.delay);
        cJSON_AddStringToObject(clock, "direction", s.direction ? "down" : "up");
        cJSON_AddBoolToObject(clock, "synced", s.synced);
    }

private:
    bool turning() const {
        for (int i = 0; i < digits_; i++) {
            if (shown_[i] != target_[i]) return true;
        }
        return false;
    }

    // One card on every flap that has not reached its value yet.
    void turn() {
        for (int i = 0; i < digits_; i++) {
            if (shown_[i] == target_[i]) continue;
            int card = shown_[i] + (direction_ ? -1 : 1);
            if (card < 0) card = kCards - 1;
            if (card >= kCards) card = 0;
            shown_[i] = card;
        }
    }

    void readTime(time_t t) {
        struct tm local;
        localtime_r(&t, &local);
        int hour = local.tm_hour;
        pm_ = hour >= 12;
        if (hours12_) {
            hour %= 12;
            if (hour == 0) hour = 12;
        }
        target_[0] = hours12_ && hour < 10 ? kBlank : hour / 10;
        target_[1] = hour % 10;
        target_[2] = local.tm_min / 10;
        target_[3] = local.tm_min % 10;
        if (seconds_) {
            target_[4] = local.tm_sec / 10;
            target_[5] = local.tm_sec % 10;
        }
    }

    void draw(Frame& out) {
        const int y = (Frame::kHeight - font_->height) / 2;
        if (!synced_) {
            text::drawCentred(out, *font_, y, seconds_ ? "--:--:--" : "--:--");
            return;
        }
        int x = (width_ - timeWidth_ - ampmWidth_) / 2;
        for (int i = 0; i < digits_; i++) {
            if (i == 2 || i == 4) {
                text::draw(out, *font_, x, y, ":");
                x += cell_ + gap_ + 1;
            }
            if (shown_[i] != kBlank) text::drawDigit(out, *font_, x, y, shown_[i]);
            x += cell_ + gap_;
        }
        if (ampm_ && hours12_) text::draw(out, text::flip7(), x + 2, 1, pm_ ? "PM" : "AM");
    }

    int width_;
    const text::Font* font_;
    int cell_;
    int gap_;
    int timeWidth_;
    int ampmWidth_;
    bool seconds_;
    bool ampm_;
    int digits_;
    int shown_[kMaxDigits] = {};
    int target_[kMaxDigits] = {};
    bool pm_ = false;
    bool hours12_ = false;
    int delay_ = kDefaultDelay;
    int direction_ = 0;    // 0 = up, 1 = down
    bool synced_ = false;
    int lastSecond_ = -1;
    int64_t lastStep_ = 0;
};

}  // namespace

REGISTER_MODE(ClockMode, clock, 60)

}  // namespace fd
