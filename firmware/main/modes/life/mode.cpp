#include <algorithm>
#include <string.h>
#include <esp_random.h>

#include "../../engine/engine.h"
#include "../../engine/mode.h"
#include "../../layout.h"

namespace fd {
namespace {

// What the interfaces show about a running game.
struct LifeStatus {
    bool running = true;
    int rule = 0;
    int speed = 10;
    bool wrap = true;
    int generation = 0;
    int population = 0;
};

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

const char* ruleName(int rule) {
    return rule >= 0 && rule < kRuleCount ? kRules[rule].name : "?";
}

// What an Event::Mode asks of this mode (`b`); `c` and `d` carry the value,
// or the x and y of a tap.
enum LifeAction { Pause = 0, Play, Clear, Random, Rule, Speed, Wrap, Tap };

// Conway and friends on the whole virtual display.  The board is only 16
// pixels high, so the edges are wrapped by default; otherwise every pattern
// dies as soon as it touches the border.
class LifeMode : public Mode {
public:
    explicit LifeMode(int width)
        : width_(width), size_(Frame::bytesFor(width)), current_(width, a_), next_(width, b_) {}

    void enter(int64_t now, ModeId previous) override {
        (void) previous;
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
        if (e.type != Event::Mode) return;
        switch ((LifeAction) e.b) {
            case Pause: running_ = false; break;
            case Play: running_ = true; nextGen_ = now; break;
            case Clear: clear(); break;
            case Random: randomize(); break;
            case Rule: if (e.c >= 0 && e.c < kRuleCount) rule_ = e.c; break;
            case Speed: if (e.c >= 1 && e.c <= 30) speed_ = e.c; break;
            case Wrap: wrap_ = e.c != 0; break;
            case Tap:
                current_.toggle(e.c, e.d);
                stuck_ = 0;
                population_ = current_.population();
                break;
            default: break;
        }
    }

    bool hasStatus() const override { return true; }

    size_t writeStatus(uint8_t* out, size_t cap) const override {
        if (cap < sizeof(LifeStatus)) return 0;
        LifeStatus s;
        s.running = running_;
        s.rule = rule_;
        s.speed = speed_;
        s.wrap = wrap_;
        s.generation = generation_;
        s.population = population_;
        memcpy(out, &s, sizeof(s));
        return sizeof(s);
    }

    // ---- interfaces: life ... ----

    const char* const* textCommands() const override {
        static const char* const words[] = {"life", nullptr};
        return words;
    }

    const char* const* websocketTypes() const override {
        static const char* const types[] = {"life", nullptr};
        return types;
    }

    const char* help() const override {
        return "life pause|play|clear|random   life rule conway|highlife|daynight|seeds|maze\n"
               "life speed <1-30>   life wrap on|off";
    }

    std::string command(const std::vector<std::string>& args, const Session& from) const override {
        (void) from;
        if (args.size() < 2) return "ERR: life pause|play|clear|random|rule|speed|wrap\n";
        std::string action = lower(args[1]);
        Event e{};
        e.type = Event::Mode;
        e.a = id();
        int value;

        if (action == "pause" || action == "play" || action == "clear" || action == "random") {
            e.b = action == "pause" ? Pause : action == "play" ? Play
                    : action == "clear" ? Clear : Random;
            return engine.post(e) ? "ok\n" : "ERR: busy\n";
        }
        if (action == "rule") {
            if (args.size() != 3) return "ERR: life rule conway|highlife|daynight|seeds|maze\n";
            std::string rule = lower(args[2]);
            for (int i = 0; i < kRuleCount; i++) {
                if (rule == kRules[i].name) {
                    e.b = Rule;
                    e.c = i;
                    if (!engine.post(e)) return "ERR: busy\n";
                    engine.setMode(id());
                    return "rule " + rule + "\n";
                }
            }
            return "ERR: unknown rule\n";
        }
        if (action == "speed") {
            if (!argNo(args, 2, value) || value < 1 || value > 30) return "ERR: life speed <1-30>\n";
            e.b = Speed;
            e.c = value;
            return engine.post(e) ? "speed " + std::to_string(value) + "\n" : "ERR: busy\n";
        }
        if (action == "wrap") {
            if (args.size() != 3) return "ERR: life wrap on|off\n";
            e.b = Wrap;
            e.c = lower(args[2]) == "on" ? 1 : 0;
            return engine.post(e) ? "ok\n" : "ERR: busy\n";
        }
        return "ERR: unknown life command\n";
    }

    void websocket(cJSON* json, const Session& from) const override {
        (void) from;
        cJSON* action = cJSON_GetObjectItemCaseSensitive(json, "action");
        cJSON* rule = cJSON_GetObjectItemCaseSensitive(json, "rule");
        cJSON* speed = cJSON_GetObjectItemCaseSensitive(json, "speed");
        cJSON* wrap = cJSON_GetObjectItemCaseSensitive(json, "wrap");
        cJSON* tap = cJSON_GetObjectItemCaseSensitive(json, "tap");
        Event e{};
        e.type = Event::Mode;
        e.a = id();
        if (cJSON_IsString(action)) {
            std::string a = lower(action->valuestring);
            e.b = a == "pause" ? Pause : a == "play" ? Play : a == "clear" ? Clear : Random;
            engine.post(e);
        } else if (cJSON_IsString(rule)) {
            e.b = Rule;
            for (int i = 0; i < kRuleCount; i++) {
                if (!strcasecmp(rule->valuestring, kRules[i].name)) e.c = i;
            }
            engine.post(e);
        } else if (cJSON_IsNumber(speed)) {
            e.b = Speed;
            e.c = std::min(30, std::max(1, speed->valueint));
            engine.post(e);
        } else if (cJSON_IsBool(wrap)) {
            e.b = Wrap;
            e.c = cJSON_IsTrue(wrap) ? 1 : 0;
            engine.post(e);
        } else if (cJSON_IsArray(tap)) {
            cJSON* x = tap->child;
            cJSON* y = x ? x->next : nullptr;
            if (cJSON_IsNumber(x) && cJSON_IsNumber(y)) {
                e.b = Tap;
                e.c = x->valueint;
                e.d = y->valueint;
                engine.post(e);
            }
        }
    }

    void statusJson(cJSON* state, const uint8_t* status, size_t len) const override {
        LifeStatus s;
        if (len == sizeof(LifeStatus)) memcpy(&s, status, sizeof(s));
        cJSON* life = cJSON_AddObjectToObject(state, "life");
        cJSON_AddBoolToObject(life, "running", s.running);
        cJSON_AddStringToObject(life, "rule", ruleName(s.rule));
        cJSON_AddNumberToObject(life, "speed", s.speed);
        cJSON_AddBoolToObject(life, "wrap", s.wrap);
        // the generation and the population are also at the top level
        cJSON_AddNumberToObject(state, "gen", s.generation);
        cJSON_AddNumberToObject(state, "pop", s.population);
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

REGISTER_MODE(LifeMode, life, 30, "game")

}  // namespace fd
