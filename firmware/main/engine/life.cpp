#include <string.h>
#include <esp_random.h>

#include "../layout.h"
#include "engine.h"

namespace fd {

namespace {

struct Rule {
    const char* name;
    uint16_t birth;     // bit n set: a dead cell with n neighbours is born
    uint16_t survive;   // bit n set: a live cell with n neighbours survives
};

// birth/survive masks of some well known rules
constexpr Rule kRules[] = {
    {"conway",   0x008, 0x00C},   // B3/S23
    {"highlife", 0x048, 0x00C},   // B36/S23
    {"daynight", 0x1F0, 0x1F8},   // B3678/S34678
    {"seeds",    0x004, 0x000},   // B2/S
    {"maze",     0x008, 0x03E},   // B3/S12345
};
constexpr int kRuleCount = sizeof(kRules) / sizeof(kRules[0]);
constexpr int kStuckLimit = 45;   // unchanged generations before we reseed

// Conway and friends on the whole virtual display.  The board is only 16
// pixels high, so the edges are wrapped by default; otherwise every pattern
// dies as soon as it touches the border.
class LifeMode : public Mode {
public:
    explicit LifeMode(int width)
        : width_(width), size_(Frame::bytesFor(width)), current_(width, a_), next_(width, b_) {}

    LifeStatus lifeStatus() const override {
        LifeStatus s;
        s.running = running_;
        s.rule = rule_;
        s.speed = speed_;
        s.wrap = wrap_;
        s.generation = generation_;
        s.population = population_;
        return s;
    }

    void enter(int64_t now) override {
        if (population_ == 0) randomize();
        nextGen_ = now;
    }

    int tick(int64_t now, Frame& out) override {
        if (running_ && now >= nextGen_) {
            step();
            nextGen_ = now + 1000000 / speed_;
        }
        memcpy(out.bits, current_.bits, size_);
        return running_ ? 1000000 / speed_ : kIdlePoll;
    }

    void handle(const Event& e, int64_t now) override {
        switch (e.type) {
            case Event::LifeAction:
                switch (e.a) {
                    case Event::LifePause: running_ = false; break;
                    case Event::LifePlay: running_ = true; nextGen_ = now; break;
                    case Event::LifeClear: clear(); break;
                    case Event::LifeRandom: randomize(); break;
                }
                break;
            case Event::LifeRule:
                if (e.a >= 0 && e.a < kRuleCount) rule_ = e.a;
                break;
            case Event::LifeSpeed:
                if (e.a >= 1 && e.a <= 30) speed_ = e.a;
                break;
            case Event::LifeWrap:
                wrap_ = e.a != 0;
                break;
            case Event::LifeTap:
                current_.toggle(e.a, e.b);
                stuck_ = 0;
                population_ = current_.population();
                break;
            default:
                break;
        }
    }

private:
    static constexpr int kIdlePoll = 100000;

    void clear() {
        current_.clear();
        population_ = 0;
        generation_ = 0;
        stuck_ = 0;
    }

    void randomize() {
        // a quarter of the cells alive: the usual sweet spot for Conway
        for (size_t i = 0; i < size_; i++) {
            current_.bits[i] = (uint8_t) (esp_random() & esp_random());
        }
        population_ = current_.population();
        generation_ = 0;
        stuck_ = 0;
    }

    inline int cell(int x, int y) const {
        if (wrap_) {
            if (x < 0) x += width_;
            if (x >= width_) x -= width_;
            if (y < 0) y += Frame::kHeight;
            if (y >= Frame::kHeight) y -= Frame::kHeight;
        } else if (x < 0 || x >= width_ || y < 0 || y >= Frame::kHeight) {
            return 0;
        }
        size_t i = (size_t) x * Frame::kHeight + y;
        return (current_.bits[i >> 3] >> (i & 7)) & 1;
    }

    void step() {
        int pop = 0;
        for (int x = 0; x < width_; x++) {
            uint16_t column = 0;
            for (int y = 0; y < Frame::kHeight; y++) {
                int n = cell(x - 1, y - 1) + cell(x, y - 1) + cell(x + 1, y - 1) +
                        cell(x - 1, y) + cell(x + 1, y) +
                        cell(x - 1, y + 1) + cell(x, y + 1) + cell(x + 1, y + 1);
                int alive = cell(x, y);
                int next = alive ? ((kRules[rule_].survive >> n) & 1) : ((kRules[rule_].birth >> n) & 1);
                if (next) {
                    column |= 1 << y;
                    pop++;
                }
            }
            next_.bits[x * 2] = (uint8_t) column;
            next_.bits[x * 2 + 1] = (uint8_t) (column >> 8);
        }

        bool unchanged = memcmp(current_.bits, next_.bits, size_) == 0;
        uint8_t* tmp = current_.bits;
        current_.bits = next_.bits;
        next_.bits = tmp;
        population_ = pop;
        generation_++;

        // an empty or frozen world is boring: start a new one
        stuck_ = (pop == 0 || unchanged) ? stuck_ + 1 : 0;
        if (stuck_ > kStuckLimit) randomize();
    }

    int width_;
    size_t size_;
    uint8_t a_[layout::kMaxFrameBytes];
    uint8_t b_[layout::kMaxFrameBytes];
    Frame current_;
    Frame next_;
    bool running_ = true;
    int rule_ = 0;
    int speed_ = 10;
    bool wrap_ = true;
    int generation_ = 0;
    int population_ = 0;
    int stuck_ = 0;
    int64_t nextGen_ = 0;
};

}  // namespace

Mode* createLifeMode(int width) {
    return new LifeMode(width);
}

}  // namespace fd
