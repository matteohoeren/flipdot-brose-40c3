#pragma once

#include <functional>
#include <stdint.h>
#include <stddef.h>
#include <vector>

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

#include "event.h"
#include "frame.h"
#include "mode.h"
#include "../layout.h"
#include "../util/bitarray.h"

class FlipdotDisplay;

namespace fd {

// What the engine tells the interfaces about the running display.  `detail`
// holds the active mode's status as written by Mode::writeStatus().
struct Status {
    ModeId mode = kNoMode;
    float fps = 0;
    uint8_t detail[kStatusBytes] = {};
    size_t detailLen = 0;
};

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
    // Tells the modes that a connection is gone.
    bool endSession(const Session& session);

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

    // ---- the modes, after start() ----
    const Mode* mode(ModeId id) const;
    // The mode answering to the first word of a text line, nullptr if none does.
    const Mode* modeForTextCommand(const char* word) const;
    // The mode answering to this "t" of a websocket message, nullptr if none does.
    const Mode* modeForWebsocket(const char* type) const;

    // ---- status for the interfaces ----
    ModeId getMode();
    Status getStatus();
    void getFrame(std::vector<uint8_t>& out);
    int getWidth();

private:
    FlipdotDisplay* display = nullptr;
    QueueHandle_t queue = nullptr;
    SemaphoreHandle_t mutex = nullptr;
    Mode* instance[kModeCount + 1] = {};
    Mode* active = nullptr;
    ModeId activeId = kNoMode;
    ModeId canvasId = kNoMode;   // always there: drawing from anywhere lands on it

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
