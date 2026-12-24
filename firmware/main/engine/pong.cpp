#include <math.h>
#include <stdio.h>

#include <esp_random.h>
#include <esp_timer.h>

#include "../layout.h"
#include "engine.h"
#include "../gfx/text.h"

namespace fd {

namespace {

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

    PongStatus pongStatus() const override {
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

    bool hasPlayers() const override {
        return left_.session != 0 || right_.session != 0;
    }

    void enter(int64_t now) override {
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
        switch (e.type) {
            case Event::PongJoin: {
                Side& side = e.a == 0 ? left_ : right_;
                if (side.session == 0 && e.session.id != 0) side.session = e.session.id;
                break;
            }
            case Event::PongDir: {
                Side& side = e.a == 0 ? left_ : right_;
                int wanted = e.b < 0 ? -1 : e.b > 0 ? 1 : 0;
                if (side.session == 0 || side.session == e.session.id) {
                    side.dir = wanted;
                    side.manualUntil = now + kManualOverrideUs;
                }
                break;
            }
            case Event::PongLeave: {
                Side& side = e.a == 0 ? left_ : right_;
                if (side.session == e.session.id || side.session == 0) side.session = 0;
                break;
            }
            case Event::PongOption:
                applyOption(e.a, e.b);
                break;
            case Event::PongReset:
                left_.score = right_.score = 0;
                left_.y = right_.y = (Frame::kHeight - paddleHeight()) / 2.0f;
                resetBall(esp_random() & 1 ? +1 : -1);
                break;
            default:
                break;
        }
    }

private:
    static void fill(PongSide& out, const Side& in) {
        out.y = (int) (in.y + 0.5f);
        out.score = in.score;
        out.dir = in.dir;
        out.human = in.session != 0;
        out.cpu = in.session == 0 && in.manualUntil < esp_timer_get_time();
    }

    inline int paddleHeight() const { return kPaddleHeight[paddle_]; }

    // option ids, see Engine::PongOption
    void applyOption(int option, int value) {
        switch (option) {
            case 0: if (value >= 0 && value <= 2) speed_ = value; break;
            case 1:
                if (value >= 0 && value <= 2) {
                    paddle_ = value;
                    clampPaddle(left_);
                    clampPaddle(right_);
                }
                break;
            case 2: score_ = value < 0 ? 0 : value > kMaxScore ? kMaxScore : value; break;
            case 3: if (value >= 0 && value <= 2) cpu_ = value; break;
            case 4: paused_ = true; break;
            case 5: paused_ = false; break;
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

Mode* createPongMode(int width) {
    return new PongMode(width);
}

}  // namespace fd
