#pragma once

#include <functional>
#include <stdint.h>
#include <stddef.h>
#include <vector>

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

#include "frame.h"
#include "../layout.h"
#include "../settings.h"
#include "../util/bitarray.h"

class FlipdotDisplay;

namespace fd {

enum class Transport : uint8_t { Web = 0, Telnet, Legacy, Serial, Udp };

// Who issued an event.  `id` is unique per connection (0 for connectionless
// transports) so a mode can bind state to it, e.g. a joined pong paddle.
struct Session {
    int id = 0;
    Transport transport = Transport::Web;
};

// Everything that can be done to the display, from any transport.  Events are
// queued and executed by the engine task, so modes never need locks.
struct Event {
    enum Type : uint8_t {
        SetMode,
        SetText,
        Pixel,          // a = x, b = y, c = 1/0
        CanvasAction,   // a = CanvasClear/CanvasFill/CanvasInvert/CanvasRandom
        Pen,            // a = 1 pen down, 0 up
        Move,           // move cursor by a, b
        CursorTo,       // a = x, b = y
        LifeAction,     // a = LifePause/LifePlay/LifeClear/LifeRandom
        LifeRule,       // a = rule index
        LifeSpeed,      // a = generations per second
        LifeWrap,       // a = 0/1
        LifeTap,        // a = x, b = y
        PongJoin,       // a = 0 left, 1 right
        PongDir,        // a = side, b = -1/0/1
        PongLeave,      // a = side
        PongOption,     // a = PongOption, b = value
        PongReset,
        ClockOption,    // a = ClockOption, b = value
        LegacyFrame,    // ptr = BitArray*, shown as the canvas (local slice)
        LegacyScroll,   // ptr = std::vector<uint16_t>*, shifts the canvas
        ExternalFrame,  // data = 224 bytes from the RS485 bus (slave role)
    };

    enum CanvasAction { CanvasClear = 0, CanvasFill, CanvasInvert, CanvasRandom };
    enum LifeAction { LifePause = 0, LifePlay, LifeClear, LifeRandom };
    // what a PongOption event changes; the value ranges are 0..2 for the
    // three-way choices, 0..99 for the score to reach (0 = endless)
    enum PongOption { PongSpeed = 0, PongPaddle, PongScore, PongCpu, PongPause, PongResume };
    // what a ClockOption event changes: 12/24 hour format, the delay between
    // two steps of the split-flap animation (milliseconds) and its direction
    enum ClockOption { ClockHours12 = 0, ClockDelay, ClockDirection };

    Type type;
    int a = 0;
    int b = 0;
    int c = 0;
    Session session;
    char* text = nullptr;       // owned, for SetText
    uint8_t* data = nullptr;    // owned, for ExternalFrame
    void* ptr = nullptr;        // owned, for LegacyFrame / LegacyScroll

    void destroy();
};

struct LifeStatus {
    bool running = true;
    int rule = 0;
    int speed = 10;
    bool wrap = true;
    int generation = 0;
    int population = 0;
};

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
    // options, see Engine::PongOption for the meaning of the values
    int speed = 1;
    int paddle = 1;
    int score = 7;
    int cpu = 1;
    bool paused = false;
};

struct ClockStatus {
    bool hours12 = false;
    int delay = 40;          // ms between two flap steps
    int direction = 0;       // 0 = up, 1 = down
    bool synced = false;     // the board knows the time
};

struct Status {
    ModeId mode = ModeId::Ticker;
    float fps = 0;
    LifeStatus life;
    PongStatus pong;
    ClockStatus clock;
};

// Base class of all display modes.  Instances live in the engine task only.
class Mode {
public:
    virtual ~Mode() = default;
    virtual void enter(int64_t now) {}
    virtual void exit() {}
    // Repaints `out` completely and returns how long the engine may wait
    // before the next call (microseconds, 0 = call again at once).
    virtual int tick(int64_t now, Frame& out) = 0;
    virtual void handle(const Event& e, int64_t now) {}

    // Status for the interfaces, only meaningful for the matching modes.
    virtual LifeStatus lifeStatus() const { return LifeStatus(); }
    virtual PongStatus pongStatus() const { return PongStatus(); }
    virtual ClockStatus clockStatus() const { return ClockStatus(); }
    // True while humans are playing, so the idle timer keeps out of the way.
    virtual bool hasPlayers() const { return false; }
};

// `width` is the width of the virtual display in pixels.
Mode* createTickerMode(int width);
Mode* createCanvasMode(int width);
Mode* createLifeMode(int width);
Mode* createPongMode(int width);
Mode* createScheduleMode(int width);
Mode* createClockMode(int width);


class Engine {
public:
    // `display` is only touched from the engine task from here on.
    void start(FlipdotDisplay* display, ModeId initialMode, const char* initialText, uint16_t initialIdleSecs);

    // Frame sink, called from the engine task right before a new frame is
    // sent to the panel.  Implementations must not block.
    void setFrameSink(std::function<void(const uint8_t* data, size_t len)> sink);

    // ---- input, safe to call from any task; false if the queue is full ----
    bool post(Event e);
    bool setMode(ModeId mode);
    bool setText(const char* text);
    bool setPixel(int x, int y, bool v);

    // ---- legacy binary protocol support ----
    bool legacyShowFrame(BitArray* frame);   // takes ownership
    bool legacyClear();
    bool legacyFill();
    bool legacySetPixel(int x, int y, bool v);
    bool legacyScroll(std::vector<uint16_t>* dataAndMask);  // takes ownership
    void setFlipSpeed(uint16_t pps);
    uint16_t getFlipSpeed();
    void setTransition(const char* name);
    const char* getTransition();
    void setIncremental(bool incremental);
    bool getIncremental();
    bool isStateKnown();
    bool isPixelValid(int x, int y);
    bool getPixel(int x, int y);
    // This board's part of the virtual display as last sent to the panel,
    // column wise LSB first.  `out` must hold boardBytes() bytes.
    void getLocalSlice(uint8_t* out, size_t len);
    static size_t boardBytes() { return layout::boardBytes(); }

    // True if board `addr` (1 = leftmost) answered recently.  Every board is
    // "online" without an RS485 chain.
    static bool chainOnline(int addr);

    // ---- status for the interfaces ----
    ModeId getMode();
    Status getStatus();
    void getFrame(std::vector<uint8_t>& out);
    int getWidth();

private:
    FlipdotDisplay* display = nullptr;
    QueueHandle_t queue = nullptr;
    SemaphoreHandle_t mutex = nullptr;
    Mode* modes[kModeCount] = {};
    Mode* active = nullptr;
    ModeId activeId = ModeId::Ticker;

    std::function<void(const uint8_t* data, size_t len)> frameSink;

    int width = layout::kMaxWidth;
    uint8_t scratchStorage[layout::kMaxFrameBytes];
    uint8_t currentStorage[layout::kMaxFrameBytes];
    BitArray* localBits = nullptr;
    int64_t lastChange = 0;
    int64_t lastPing = 0;

    Status published;
    int64_t lastInteraction = 0;
    int64_t lastFrame = 0;
    int frameCounter = 0;
    int64_t fpsWindow = 0;
    float fps = 0;
    uint16_t idleTimeout = 300;
    bool bootIdle = true;   // the boot message uses its own, shorter timeout

    static void task(void* param);
    void run();
    void switchMode(ModeId mode, int64_t now);
    void present(const Frame& frame);
    void pingChain(int64_t now);
    void dispatch(const Event& e, int64_t now);
    bool idle(int64_t now);
};

extern Engine engine;

}  // namespace fd
