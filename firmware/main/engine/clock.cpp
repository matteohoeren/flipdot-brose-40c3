#include <stdio.h>
#include <string.h>
#include <time.h>

#include <esp_random.h>
#include <esp_timer.h>

#include "engine.h"
#include "../gfx/text.h"
#include "../layout.h"
#include "../libs/clock.h"

namespace fd {

namespace {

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
constexpr int kCards = 11;         // 0..9 plus a blank card
constexpr int kBlank = 10;
constexpr int kMaxDigits = 6;
constexpr int kDefaultDelay = 40;  // ms per card
constexpr int kMinDelay = 10;
constexpr int kMaxDelay = 250;
constexpr int kIdleTickUs = 200000;
constexpr int kMaxGap = 10;        // dots between two digits on wide displays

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

    ClockStatus clockStatus() const override {
        ClockStatus s;
        s.hours12 = hours12_;
        s.delay = delay_;
        s.direction = direction_;
        s.synced = synced_;
        return s;
    }

    void enter(int64_t now) override {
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
        if (e.type != Event::ClockOption) return;
        switch (e.a) {
            case Event::ClockHours12:
                hours12_ = e.b != 0;
                lastSecond_ = -1;
                break;
            case Event::ClockDelay:
                delay_ = e.b < kMinDelay ? kMinDelay : e.b > kMaxDelay ? kMaxDelay : e.b;
                break;
            case Event::ClockDirection:
                direction_ = e.b ? 1 : 0;
                break;
            default:
                break;
        }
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

Mode* createClockMode(int width) {
    return new ClockMode(width);
}

}  // namespace fd
