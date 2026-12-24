#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <esp_random.h>
#include <esp_timer.h>

#include "../../engine/engine.h"
#include "../../engine/mode.h"
#include "../../gfx/text.h"
#include "../../layout.h"

namespace fd {
namespace {

// What the interfaces show about a running game.
struct PongSide {
    int y = 6;
    int score = 0;
    int dir = 0;
    bool human = false;     // a session has joined this side
    bool cpu = true;        // CPU steers while nobody plays
};

struct PongStatus {
    float ballX = 0;
    float ballY = 0;
    bool visible = false;
    PongSide left;
    PongSide right;
    bool serving = true;
    // options, see PongOption for the meaning of the values
    int speed = 1;
    int paddle = 1;
    int score = 7;
    int cpu = 1;
    bool paused = false;
};

// Options, indexed as in the protocol/status.
constexpr float kBaseSpeed[] = {40.0f, 55.0f, 75.0f};      // slow, normal, fast
constexpr float kMaxSpeed[] = {110.0f, 150.0f, 200.0f};
constexpr int kPaddleHeight[] = {3, 4, 6};                 // short, normal, long
constexpr float kPaddleSpeed = 45.0f;                      // pixels per second, players
constexpr float kCpuSpeed[] = {22.0f, 32.0f, 46.0f};       // easy, normal, hard
// how close (as a fraction of the field width) the ball has to come before
// the CPU starts chasing it instead of waiting in the middle
constexpr float kCpuAlert[] = {0.45f, 0.7f, 1.0f};

constexpr int kPaddleWidth = 1;
constexpr int kBallSize = 2;
constexpr int kServeDelayUs = 1200000;
constexpr int64_t kManualOverrideUs = 3000000;
constexpr int kTickUs = 15000;
constexpr int kMaxScore = 99;

// What an Event::Mode asks of this mode (`b`); `c` and `d` are the side and
// the direction, or the option and its value.
enum PongAction { Join = 0, Dir, Leave, Option, Reset };
enum PongOption { Speed = 0, Paddle, Score, Cpu, Pause, Resume };

// The options with three values, as the interfaces name them.
struct Choice {
    const char* name;             // the key on every interface
    PongOption option;
    const char* const values[3];  // value 0, 1, 2
};
constexpr Choice kChoices[] = {
    {"speed", Speed, {"slow", "normal", "fast"}},
    {"paddle", Paddle, {"short", "normal", "long"}},
    {"cpu", Cpu, {"easy", "normal", "hard"}},
};

const char* choiceName(PongOption option, int value) {
    for (const Choice& choice : kChoices) {
        if (choice.option == option) return choice.values[value >= 0 && value < 3 ? value : 1];
    }
    return "?";
}

struct Side {
    int session = 0;          // session id that joined, 0 = nobody
    float y = 6;
    int dir = 0;
    int score = 0;
    int64_t manualUntil = 0;  // CPU stays out of the way while somebody steers directly
};

// Two paddles, one ball.  A side nobody joined is steered by the CPU, so the
// game also works with a single player or none at all.
class PongMode : public Mode {
public:
    explicit PongMode(int width) : width_(width) {}

    bool yields() const override {
        // only a game nobody plays gives the display back to the default mode
        return left_.session == 0 && right_.session == 0;
    }

    void enter(int64_t now, ModeId previous) override {
        (void) previous;
        lastTick_ = now;
        resetBall(+1);
    }

    int tick(int64_t now, Frame& out) override {
        float dt = (float) (now - lastTick_) / 1e6f;
        lastTick_ = now;
        if (dt > 0.1f) dt = 0.1f;

        step(dt, now);
        draw(out);
        return kTickUs;
    }

    void handle(const Event& e, int64_t now) override {
        if (e.type != Event::Mode) return;
        switch ((PongAction) e.b) {
            case Join: {
                Side& side = e.c == 0 ? left_ : right_;
                if (side.session == 0 && e.session.id != 0) side.session = e.session.id;
                break;
            }
            case Dir: {
                Side& side = e.c == 0 ? left_ : right_;
                int wanted = e.d < 0 ? -1 : e.d > 0 ? 1 : 0;
                if (side.session == 0 || side.session == e.session.id) {
                    side.dir = wanted;
                    side.manualUntil = now + kManualOverrideUs;
                }
                break;
            }
            case Leave: {
                Side& side = e.c == 0 ? left_ : right_;
                if (side.session == e.session.id || side.session == 0) side.session = 0;
                break;
            }
            case Option:
                applyOption(e.c, e.d);
                break;
            case Reset:
                left_.score = right_.score = 0;
                left_.y = right_.y = (Frame::kHeight - paddleHeight()) / 2.0f;
                resetBall(esp_random() & 1 ? +1 : -1);
                break;
            default:
                break;
        }
    }

    void sessionEnded(const Session& session) override {
        // its paddles are free again
        if (left_.session == session.id) left_.session = 0;
        if (right_.session == session.id) right_.session = 0;
    }

    bool hasStatus() const override { return true; }

    size_t writeStatus(uint8_t* out, size_t cap) const override {
        if (cap < sizeof(PongStatus)) return 0;
        PongStatus s = status();
        memcpy(out, &s, sizeof(s));
        return sizeof(s);
    }

    // ---- interfaces: pong ... ----

    const char* const* textCommands() const override {
        static const char* const words[] = {"pong", nullptr};
        return words;
    }

    const char* const* websocketTypes() const override {
        static const char* const types[] = {"pong", nullptr};
        return types;
    }

    const char* help() const override {
        return "pong join left|right   pong up|down|stop [left|right]   pong leave   pong reset\n"
               "pong speed slow|normal|fast   paddle short|normal|long   cpu easy|normal|hard\n"
               "pong score <0-99>   pong pause|resume";
    }

    std::string command(const std::vector<std::string>& args, const Session& from) const override {
        if (args.size() < 2) return statusText(id());
        std::string action = lower(args[1]);
        Event e{};
        e.type = Event::Mode;
        e.a = id();
        e.session = from;
        int value;

        if (action == "join") {
            if (args.size() != 3 || (lower(args[2]) != "left" && lower(args[2]) != "right")) {
                return "ERR: pong join left|right\n";
            }
            int side = lower(args[2]) == "left" ? 0 : 1;
            PongStatus p = published(id());
            if ((side == 0 ? p.left.human : p.right.human) && from.id != 0) return "ERR: side is taken\n";
            e.b = Join;
            e.c = side;
            if (!engine.post(e)) return "ERR: busy\n";
            engine.setMode(id());
            return "joined " + lower(args[2]) + " (pong up|down|stop)\n";
        }
        if (action == "leave") {
            e.b = Leave;
            e.c = args.size() > 2 ? (lower(args[2]) == "right" ? 1 : 0) : -1;
            if (e.c < 0) {
                for (int side = 0; side < 2; side++) {
                    e.c = side;
                    engine.post(e);
                }
            } else if (!engine.post(e)) {
                return "ERR: busy\n";
            }
            return "left the game\n";
        }
        if (action == "reset") {
            e.b = Reset;
            return engine.post(e) ? "ok\n" : "ERR: busy\n";
        }
        if (action == "pause" || action == "resume") {
            e.b = Option;
            e.c = action == "pause" ? Pause : Resume;
            return engine.post(e) ? "ok\n" : "ERR: busy\n";
        }
        if (action == "speed" || action == "paddle" || action == "cpu") {
            // three-way choices, slow/short/easy first
            if (args.size() != 3) return "ERR: pong speed slow|normal|fast, paddle short|normal|long, cpu easy|normal|hard\n";
            const Choice* choice = nullptr;
            for (const Choice& c : kChoices) {
                if (action == c.name) choice = &c;
            }
            for (int v = 0; v < 3; v++) {
                if (lower(args[2]) == choice->values[v]) {
                    e.b = Option;
                    e.c = choice->option;
                    e.d = v;
                    return engine.post(e) ? std::string(choice->values[v]) + "\n" : "ERR: busy\n";
                }
            }
            return "ERR: unknown value\n";
        }
        if (action == "score") {
            if (!argNo(args, 2, value) || value < 0 || value > 99) return "ERR: pong score <0-99, 0 = endless>\n";
            e.b = Option;
            e.c = Score;
            e.d = value;
            return engine.post(e) ? "ok\n" : "ERR: busy\n";
        }
        int dir = action == "up" ? -1 : action == "down" ? 1 : action == "stop" ? 0 : -2;
        if (dir == -2) return statusText(id());
        // moves the paddle(s) this session joined; with an explicit side it
        // also works for one-shot transports like UDP
        e.b = Dir;
        e.d = dir;
        if (args.size() > 2) {
            e.c = lower(args[2]) == "right" ? 1 : 0;
            return engine.post(e) ? "ok\n" : "ERR: busy\n";
        }
        PongStatus p = published(id());
        bool any = false;
        for (int side = 0; side < 2; side++) {
            bool human = side == 0 ? p.left.human : p.right.human;
            if (!human || from.id == 0) {
                e.c = side;
                any = engine.post(e) || any;
            }
        }
        return any ? "ok\n" : "ERR: pong join left|right first\n";
    }

    void websocket(cJSON* json, const Session& from) const override {
        cJSON* join = cJSON_GetObjectItemCaseSensitive(json, "join");
        cJSON* dir = cJSON_GetObjectItemCaseSensitive(json, "dir");
        cJSON* leave = cJSON_GetObjectItemCaseSensitive(json, "leave");
        cJSON* action = cJSON_GetObjectItemCaseSensitive(json, "action");
        Event e{};
        e.type = Event::Mode;
        e.a = id();
        e.session = from;
        if (cJSON_IsString(join)) {
            e.b = Join;
            e.c = !strcmp(join->valuestring, "right") ? 1 : 0;
            engine.post(e);
            engine.setMode(id());
        } else if (cJSON_IsObject(dir)) {
            cJSON* side = cJSON_GetObjectItemCaseSensitive(dir, "side");
            cJSON* d = cJSON_GetObjectItemCaseSensitive(dir, "dir");
            if (cJSON_IsString(side) && cJSON_IsNumber(d)) {
                e.b = Dir;
                e.c = !strcmp(side->valuestring, "right") ? 1 : 0;
                e.d = std::min(1, std::max(-1, d->valueint));
                engine.post(e);
            }
        } else if (cJSON_IsString(leave)) {
            e.b = Leave;
            e.c = !strcmp(leave->valuestring, "right") ? 1 : 0;
            engine.post(e);
        } else if (cJSON_IsString(action) && !strcmp(action->valuestring, "reset")) {
            e.b = Reset;
            engine.post(e);
        } else if (cJSON_IsString(action) && (!strcmp(action->valuestring, "pause") || !strcmp(action->valuestring, "resume"))) {
            e.b = Option;
            e.c = !strcmp(action->valuestring, "pause") ? Pause : Resume;
            engine.post(e);
        } else if (cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(json, "options"))) {
            cJSON* options = cJSON_GetObjectItemCaseSensitive(json, "options");
            for (const Choice& choice : kChoices) {
                cJSON* value = cJSON_GetObjectItemCaseSensitive(options, choice.name);
                if (!cJSON_IsString(value)) continue;
                for (int v = 0; v < 3; v++) {
                    if (!strcasecmp(value->valuestring, choice.values[v])) {
                        e.b = Option;
                        e.c = choice.option;
                        e.d = v;
                        engine.post(e);
                    }
                }
            }
            cJSON* score = cJSON_GetObjectItemCaseSensitive(options, "score");
            if (cJSON_IsNumber(score)) {
                e.b = Option;
                e.c = Score;
                e.d = std::min(99, std::max(0, score->valueint));
                engine.post(e);
            }
        }
    }

    void statusJson(cJSON* state, const uint8_t* status, size_t len) const override {
        PongStatus s;
        if (len == sizeof(PongStatus)) memcpy(&s, status, sizeof(s));
        cJSON* pong = cJSON_AddObjectToObject(state, "pong");
        cJSON* ball = cJSON_AddArrayToObject(pong, "ball");
        cJSON_AddItemToArray(ball, cJSON_CreateNumber(s.ballX));
        cJSON_AddItemToArray(ball, cJSON_CreateNumber(s.ballY));
        for (int side = 0; side < 2; side++) {
            const PongSide& p = side == 0 ? s.left : s.right;
            cJSON* obj = cJSON_AddObjectToObject(pong, side == 0 ? "left" : "right");
            cJSON_AddNumberToObject(obj, "y", p.y);
            cJSON_AddNumberToObject(obj, "score", p.score);
            cJSON_AddNumberToObject(obj, "dir", p.dir);
            if (p.human) cJSON_AddStringToObject(obj, "player", "web");
            else if (p.cpu) cJSON_AddStringToObject(obj, "player", "cpu");
            else cJSON_AddNullToObject(obj, "player");
            cJSON_AddBoolToObject(obj, "joined", p.human);
        }
        cJSON_AddBoolToObject(pong, "serving", s.serving);
        cJSON* options = cJSON_AddObjectToObject(pong, "options");
        cJSON_AddStringToObject(options, "speed", choiceName(Speed, s.speed));
        cJSON_AddStringToObject(options, "paddle", choiceName(Paddle, s.paddle));
        cJSON_AddNumberToObject(options, "score", s.score);
        cJSON_AddStringToObject(options, "cpu", choiceName(Cpu, s.cpu));
        cJSON_AddBoolToObject(options, "paused", s.paused);
    }

private:
    PongStatus status() const {
        PongStatus s;
        s.ballX = ballX_;
        s.ballY = ballY_;
        s.visible = visible_;
        s.serving = serving_;
        s.speed = speed_;
        s.paddle = paddle_;
        s.score = score_;
        s.cpu = cpu_;
        s.paused = paused_;
        fill(s.left, left_);
        fill(s.right, right_);
        return s;
    }

    // The published status while this mode runs, or the defaults otherwise.
    static PongStatus published(ModeId id) {
        PongStatus s;
        Status st = engine.getStatus();
        if (st.mode == id && st.detailLen == sizeof(PongStatus)) memcpy(&s, st.detail, sizeof(s));
        return s;
    }

    // `pong` without arguments: the game in two lines
    static std::string statusText(ModeId id) {
        PongStatus p = published(id);
        char buffer[160];
        snprintf(buffer, sizeof(buffer),
                 "pong %d:%d, left %s, right %s%s\n"
                 "ball %s, paddle %s, cpu %s, %s\n",
                 p.left.score, p.right.score, p.left.human ? "human" : (p.left.cpu ? "cpu" : "manual"),
                 p.right.human ? "human" : (p.right.cpu ? "cpu" : "manual"), p.paused ? ", paused" : "",
                 choiceName(Speed, p.speed), choiceName(Paddle, p.paddle), choiceName(Cpu, p.cpu),
                 p.score > 0 ? ("first to " + std::to_string(p.score)).c_str() : "endless");
        return buffer;
    }

    static void fill(PongSide& out, const Side& in) {
        out.y = (int) (in.y + 0.5f);
        out.score = in.score;
        out.dir = in.dir;
        out.human = in.session != 0;
        out.cpu = in.session == 0 && in.manualUntil < esp_timer_get_time();
    }

    inline int paddleHeight() const { return kPaddleHeight[paddle_]; }

    void applyOption(int option, int value) {
        switch (option) {
            case Speed: if (value >= 0 && value <= 2) speed_ = value; break;
            case Paddle:
                if (value >= 0 && value <= 2) {
                    paddle_ = value;
                    clampPaddle(left_);
                    clampPaddle(right_);
                }
                break;
            case Score: score_ = value < 0 ? 0 : value > kMaxScore ? kMaxScore : value; break;
            case Cpu: if (value >= 0 && value <= 2) cpu_ = value; break;
            case Pause: paused_ = true; break;
            case Resume: paused_ = false; break;
            default: break;
        }
    }

    // The field of a single module is a quarter of four: scale the speeds so
    // the ball needs about the same time to cross, but never slower than a
    // crawl.
    inline float scale() const {
        float s = (float) width_ / (4 * layout::kModuleWidth);
        return s > 1.0f ? 1.0f : (s < 0.55f ? 0.55f : s);
    }

    void resetBall(int direction) {
        ballX_ = width_ / 2.0f - kBallSize / 2.0f;
        ballY_ = (float) ((esp_random() % (Frame::kHeight - kBallSize - 2)) + 1);
        float speed = kBaseSpeed[speed_] * scale();
        const float angles[] = {-0.6f, -0.25f, 0.25f, 0.6f};
        float a = angles[esp_random() % 4];
        velX_ = speed * (1.0f - fabsf(a)) * direction;
        velY_ = speed * a;
        visible_ = false;
        serving_ = true;
        serveAt_ = esp_timer_get_time() + kServeDelayUs;
    }

    void score(int side) {
        (side == 0 ? left_ : right_).score++;
        if (score_ > 0 && (left_.score >= score_ || right_.score >= score_)) {
            // match over: start a new one
            left_.score = right_.score = 0;
        }
        // the loser serves
        resetBall(side == 0 ? -1 : +1);
    }

    void clampPaddle(Side& side) {
        if (side.y < 0) side.y = 0;
        float max = (float) (Frame::kHeight - paddleHeight());
        if (side.y > max) side.y = max;
    }

    void step(float dt, int64_t now) {
        // paddles (the CPU only chases a ball that is on its way)
        movePaddle(left_, dt, now, -1);
        movePaddle(right_, dt, now, +1);

        if (paused_) return;

        if (serving_) {
            if (now >= serveAt_) {
                serving_ = false;
                visible_ = true;
            } else {
                return;
            }
        }

        // sub-steps keep the ball from tunnelling through a paddle
        int steps = (int) (dt / 0.004f) + 1;
        float h = dt / steps;
        for (int i = 0; i < steps; i++) {
            ballX_ += velX_ * h;
            ballY_ += velY_ * h;

            if (ballY_ < 0) { ballY_ = -ballY_; velY_ = -velY_; }
            if (ballY_ > Frame::kHeight - kBallSize) {
                ballY_ = 2.0f * (Frame::kHeight - kBallSize) - ballY_;
                velY_ = -velY_;
            }

            // a paddle is hit when the ball's edge crosses its face
            float prevX = ballX_ - velX_ * h;
            const float leftFace = kLeftX + kPaddleWidth;
            if (velX_ < 0 && ballX_ <= leftFace && prevX >= leftFace && hits(left_)) {
                bounce(left_, +1, leftFace);
            }
            const float rightFace = width_ - 1 - kLeftX - kPaddleWidth;
            if (velX_ > 0 && ballX_ + kBallSize >= rightFace && prevX + kBallSize <= rightFace && hits(right_)) {
                bounce(right_, -1, rightFace - kBallSize);
            }

            if (ballX_ + kBallSize < -2) { score(1); return; }
            if (ballX_ > width_ + 2) { score(0); return; }
        }
    }

    inline bool hits(const Side& side) const {
        return ballY_ + kBallSize > side.y && ballY_ < side.y + paddleHeight();
    }

    void movePaddle(Side& side, float dt, int64_t now, int approach) {
        bool cpu = side.session == 0 && side.manualUntil <= now;
        float maxMove = (cpu ? kCpuSpeed[cpu_] : kPaddleSpeed) * scale() * dt;
        float target;
        if (cpu) {
            // wait near the middle, go for the ball when it comes close enough
            float center = Frame::kHeight - paddleHeight();
            center /= 2.0f;
            float distance = approach * velX_ > 0 ? (approach > 0 ? width_ - ballX_ : ballX_) : width_;
            if (distance <= kCpuAlert[cpu_] * width_) {
                center = ballY_ + kBallSize / 2.0f - paddleHeight() / 2.0f;
            }
            target = center;
        } else {
            target = side.y + side.dir * 1000.0f;     // follow the player's wish
        }
        float diff = target - side.y;
        if (fabsf(diff) <= maxMove) side.y = target;
        else side.y += diff > 0 ? maxMove : -maxMove;

        clampPaddle(side);
    }

    void bounce(const Side& side, int direction, float x) {
        float paddleCenter = side.y + paddleHeight() / 2.0f;
        float ballCenter = ballY_ + kBallSize / 2.0f;
        float offset = (ballCenter - paddleCenter) / (paddleHeight() / 2.0f + kBallSize / 2.0f);
        if (offset < -1) offset = -1;
        if (offset > 1) offset = 1;

        float speed = sqrtf(velX_ * velX_ + velY_ * velY_) + 4.0f * scale();
        float maximum = kMaxSpeed[speed_] * scale();
        if (speed > maximum) speed = maximum;
        float angle = offset * 0.9f;    // up to ~64 degrees
        velX_ = speed * cosf(angle) * direction;
        velY_ = speed * sinf(angle);
        ballX_ = x;
    }

    void draw(Frame& out) {
        out.clear();
        for (int y = 0; y < paddleHeight(); y++) {
            out.set(kLeftX, (int) (left_.y + 0.5f) + y, true);
            out.set(width_ - 1 - kLeftX, (int) (right_.y + 0.5f) + y, true);
        }
        // net
        for (int y = 0; y < Frame::kHeight; y += 2) out.set(width_ / 2, y, true);

        // big digits on a wide field, small ones where they would cover it
        const text::Font& digits = width_ >= 3 * layout::kModuleWidth ? text::digits10() : text::digits6();
        char score[8];
        snprintf(score, sizeof(score), "%d %d", left_.score, right_.score);
        text::drawCentred(out, digits, (Frame::kHeight - digits.height) / 2, score);

        if (visible_ && !paused_) {
            int bx = (int) (ballX_ + 0.5f);
            int by = (int) (ballY_ + 0.5f);
            for (int dx = 0; dx < kBallSize; dx++) {
                for (int dy = 0; dy < kBallSize; dy++) out.set(bx + dx, by + dy, true);
            }
        } else if (paused_) {
            // "II" where the ball waits
            int bx = (int) (ballX_ + 0.5f);
            int by = (int) (ballY_ + 0.5f);
            out.set(bx, by, true);
            out.set(bx, by + 1, true);
            out.set(bx + 1, by, true);
            out.set(bx + 1, by + 1, true);
        }
    }

    static constexpr int kLeftX = 2;

    int width_;
    Side left_, right_;
    float ballX_ = 0, ballY_ = 0;
    float velX_ = 0, velY_ = 0;
    bool visible_ = false;
    bool serving_ = true;
    int64_t serveAt_ = 0;
    int64_t lastTick_ = 0;

    // options
    int speed_ = 1;
    int paddle_ = 1;
    int score_ = 7;
    int cpu_ = 1;
    bool paused_ = false;
};

}  // namespace

REGISTER_MODE(PongMode, pong, 40)

}  // namespace fd
