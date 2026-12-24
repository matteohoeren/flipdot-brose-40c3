#include "engine.h"

#include <string.h>

#include <esp_log.h>
#include <esp_timer.h>

#include "../chain/chain.h"
#include "../controllers/flipdotdisplay.h"

#define TAG "engine"

namespace fd {

Engine engine;

void Event::destroy() {
    delete[] text;
    delete[] data;
    if (type == Event::LegacyFrame) delete (BitArray*) ptr;
    if (type == Event::LegacyScroll) delete (std::vector<uint16_t>*) ptr;
}

namespace {

// Maps the transition setting to the flip-dot controller's order.
FlipdotDisplay::TransitionMode transitionFromName(const char* name) {
    if (!strcmp(name, "rtl")) return FlipdotDisplay::RIGHT_TO_LEFT;
    if (!strcmp(name, "random")) return FlipdotDisplay::RANDOM;
    if (!strcmp(name, "down")) return FlipdotDisplay::TOP_DOWN;
    if (!strcmp(name, "up")) return FlipdotDisplay::BOTTOM_UP;
    return FlipdotDisplay::LEFT_TO_RIGHT;
}

const char* transitionToName(FlipdotDisplay::TransitionMode mode) {
    switch (mode) {
        case FlipdotDisplay::RIGHT_TO_LEFT: return "rtl";
        case FlipdotDisplay::RANDOM: return "random";
        case FlipdotDisplay::TOP_DOWN: return "down";
        case FlipdotDisplay::BOTTOM_UP: return "up";
        default: return "ltr";
    }
}

}  // namespace

void Engine::start(FlipdotDisplay* display, ModeId initialMode, const char* initialText, uint16_t initialIdleSecs) {
    this->display = display;
    queue = xQueueCreate(32, sizeof(Event));
    mutex = xSemaphoreCreateMutex();

    Settings s = settings.get();
    width = layout::width();
    idleTimeout = initialIdleSecs;
    settings.setTickerText(initialText);

    // every mode gets its instance and, with it, the id events name it by
    for (int i = 0; i < kModeCount; i++) {
        instance[i + 1] = kModeTable[i]->create(width);
        if (instance[i + 1]) instance[i + 1]->id_ = (ModeId) (i + 1);
    }
    modes::ordered();   // sorts the list once, before the interfaces use it
    canvasId = modes::find("canvas");

    localBits = new BitArray(layout::boardWidth() * Frame::kHeight);

    setFlipSpeed(s.flip_speed);
    setTransition(s.transition);

    // flip-dot panels keep their dots through a power cycle: actively blank
    // ours and start from a known state
    Frame frame(width, scratchStorage);
    frame.clear();
    memset(currentStorage, 0, frame.size);
    localBits->copy_from(frame.bits, layout::boardBytes());
    display->display(*localBits);

    switchMode(initialMode, esp_timer_get_time());
    lastInteraction = esp_timer_get_time();

    xTaskCreatePinnedToCore(Engine::task, "engine", 6144, this, configMAX_PRIORITIES - 1, nullptr, 1);
}

void Engine::task(void* param) {
    ((Engine*) param)->run();
}

void Engine::setFrameSink(std::function<void(const uint8_t* data, size_t len)> sink) {
    frameSink = sink;
}

bool Engine::post(Event e) {
    if (queue == nullptr) return false;
    if (xQueueSend(queue, &e, 0) != pdTRUE) {
        e.destroy();
        ESP_LOGW(TAG, "event queue full, dropping event");
        return false;
    }
    return true;
}

bool Engine::endSession(const Session& session) {
    Event e{};
    e.type = Event::SessionEnd;
    e.session = session;
    return post(e);
}

bool Engine::setMode(ModeId mode) {
    if (mode == kNoMode || !instance[mode]) return false;
    Event e{};
    e.type = Event::SetMode;
    e.a = (int) mode;
    return post(e);
}

bool Engine::setText(const char* text) {
    Event e{};
    e.type = Event::SetText;
    e.text = new char[strlen(text) + 1];
    strcpy(e.text, text);
    return post(e);
}

bool Engine::setPixel(int x, int y, bool v) {
    Event e{};
    e.type = Event::Pixel;
    e.a = x;
    e.b = y;
    e.c = v;
    return post(e);
}

bool Engine::legacyShowFrame(BitArray* frame) {
    Event e{};
    e.type = Event::LegacyFrame;
    e.ptr = frame;
    if (!post(e)) {
        delete frame;
        return false;
    }
    return true;
}

bool Engine::legacyClear() {
    Event e{};
    e.type = Event::CanvasAction;
    e.a = Event::CanvasClear;
    if (!post(e)) return false;
    return true;
}

bool Engine::legacyFill() {
    Event e{};
    e.type = Event::CanvasAction;
    e.a = Event::CanvasFill;
    if (!post(e)) return false;
    return true;
}

bool Engine::legacySetPixel(int x, int y, bool v) {
    Event e{};
    e.type = Event::Pixel;
    e.a = x;
    e.b = y;
    e.c = v;
    if (!post(e)) return false;
    return true;
}

bool Engine::legacyScroll(std::vector<uint16_t>* dataAndMask) {
    Event e{};
    e.type = Event::LegacyScroll;
    e.ptr = dataAndMask;
    if (!post(e)) {
        delete dataAndMask;
        return false;
    }
    return true;
}

void Engine::setFlipSpeed(uint16_t pps) {
    if (display) display->setPixelsPerSecond(pps);
}

uint16_t Engine::getFlipSpeed() {
    return display ? display->getPixelsPerSecond() : 0;
}

void Engine::setTransition(const char* name) {
    if (display) display->setTransitionMode(transitionFromName(name));
}

const char* Engine::getTransition() {
    return display ? transitionToName(display->getTransitionMode()) : "ltr";
}

void Engine::setIncremental(bool incremental) {
    if (display) display->setDisplayMode(incremental ? FlipdotDisplay::INCREMENTAL : FlipdotDisplay::OVERRIDE);
}

bool Engine::getIncremental() {
    return display && display->getDisplayMode() == FlipdotDisplay::INCREMENTAL;
}

bool Engine::isStateKnown() {
    return display && display->is_state_known();
}

bool Engine::isPixelValid(int x, int y) {
    return x >= 0 && x < layout::boardWidth() && y >= 0 && y < Frame::kHeight;
}

bool Engine::getPixel(int x, int y) {
    return display && display->get_pixel(x, y);
}

void Engine::getLocalSlice(uint8_t* out, size_t len) {
    if (mutex == nullptr || len < layout::boardBytes()) return;
    xSemaphoreTake(mutex, portMAX_DELAY);
    memcpy(out, currentStorage + (layout::address() - 1) * layout::boardBytes(), layout::boardBytes());
    xSemaphoreGive(mutex);
}

ModeId Engine::getMode() {
    return activeId;
}

const Mode* Engine::mode(ModeId id) const {
    return modes::valid(id) ? instance[id] : nullptr;
}

const Mode* Engine::modeForTextCommand(const char* word) const {
    for (int i = 0; i < kModeCount; i++) {
        const Mode* mode = instance[modes::ordered()[i]];
        if (!mode) continue;
        for (const char* const* w = mode->textCommands(); w && *w; w++) {
            if (!strcasecmp(word, *w)) return mode;
        }
    }
    return nullptr;
}

const Mode* Engine::modeForWebsocket(const char* type) const {
    for (int i = 0; i < kModeCount; i++) {
        const Mode* mode = instance[modes::ordered()[i]];
        if (!mode) continue;
        for (const char* const* t = mode->websocketTypes(); t && *t; t++) {
            if (!strcmp(type, *t)) return mode;
        }
    }
    return nullptr;
}

Status Engine::getStatus() {
    Status s;
    if (mutex == nullptr) return s;
    xSemaphoreTake(mutex, portMAX_DELAY);
    s = published;
    xSemaphoreGive(mutex);
    return s;
}

void Engine::getFrame(std::vector<uint8_t>& out) {
    if (mutex == nullptr) return;
    xSemaphoreTake(mutex, portMAX_DELAY);
    out.assign(currentStorage, currentStorage + layout::frameBytes());
    xSemaphoreGive(mutex);
}

int Engine::getWidth() {
    return width;
}

bool Engine::chainOnline(int addr) {
    if (chain::role() != chain::Role::Master || addr == layout::address()) return true;
    return chain::online(addr);
}

void Engine::switchMode(ModeId mode, int64_t now) {
    if (active) active->exit();
    ModeId previous = activeId;
    active = instance[mode];
    activeId = active ? mode : kNoMode;
    // the mode decides what a switch means to it; the ticker, for one, drops
    // a message somebody sent and shows the default text again
    if (active) active->enter(now, previous);
    ESP_LOGI(TAG, "mode %s", modes::name(activeId));
}

void Engine::dispatch(const Event& e, int64_t now) {
    if (e.type == Event::SetMode) {
        ModeId mode = (ModeId) e.a;
        if (mode != activeId) switchMode(mode, now);
        return;
    }

    // every mode lets go of whatever it bound to the connection
    if (e.type == Event::SessionEnd) {
        for (int i = 1; i <= kModeCount; i++) {
            if (instance[i]) instance[i]->sessionEnded(e.session);
        }
        return;
    }

    // drawing on the canvas from any other mode switches to the canvas, the
    // pixel would be invisible otherwise
    if (canvasId != kNoMode && activeId != canvasId &&
        (e.type == Event::Pixel || e.type == Event::CanvasAction || e.type == Event::LegacyFrame ||
         e.type == Event::LegacyScroll || e.type == Event::Pen || e.type == Event::Move ||
         e.type == Event::CursorTo)) {
        switchMode(canvasId, now);
    }

    if (e.type == Event::Mode) {
        // reaches its mode whether or not that is the active one, so options
        // can be set before the switch to the mode is processed
        if (e.a > 0 && e.a <= kModeCount && instance[e.a]) instance[e.a]->handle(e, now);
    } else if (active) {
        active->handle(e, now);
    }
}

void Engine::present(const Frame& frame) {
    if (memcmp(frame.bits, currentStorage, frame.size) == 0) return;
    lastChange = esp_timer_get_time();

    // Publish first: from now on this is what the panel shows, and the web
    // UI can animate along with the real dots while we are busy flipping.
    {
        xSemaphoreTake(mutex, portMAX_DELAY);
        memcpy(currentStorage, frame.bits, frame.size);
        xSemaphoreGive(mutex);
    }
    if (frameSink) frameSink(currentStorage, frame.size);

    // hand the other boards their slices, then flip our own
    if (chain::role() == chain::Role::Master) {
        const size_t bytes = layout::boardBytes();
        for (int board = 1; board <= layout::boards(); board++) {
            if (board == layout::address() || chain::skip(board)) continue;
            chain::send(board, chain::FRAME, frame.bits + (board - 1) * bytes, bytes, 30);
        }
    }
    localBits->copy_from(frame.bits + (layout::address() - 1) * layout::boardBytes(), layout::boardBytes());
    display->display(*localBits);

    frameCounter++;
}

void Engine::pingChain(int64_t now) {
    // while nothing changes the slaves get no frames: ask them now and then
    // so the interfaces can tell whether the chain is complete
    if (chain::role() != chain::Role::Master) return;
    if (now - lastChange < 3000000 || now - lastPing < 5000000) return;
    lastPing = now;
    for (int board = 1; board <= layout::boards(); board++) {
        if (board != layout::address()) chain::send(board, chain::PING, nullptr, 0, 30);
    }
}

void Engine::run() {
    Frame frame(width, scratchStorage);
    Event event;

    if (chain::role() == chain::Role::Slave) {
        // a slave has nothing to say: it only shows the slice the master sends
        while (true) {
            if (xQueueReceive(queue, &event, portMAX_DELAY) == pdTRUE && event.type == Event::ExternalFrame) {
                memcpy(frame.bits, event.data, layout::boardBytes());
                present(frame);
            }
            event.destroy();
        }
    }

    while (true) {
        int64_t now = esp_timer_get_time();
        frame.clear();
        int waitUs = active ? active->tick(now, frame) : 100000;
        present(frame);
        pingChain(now);

        // publish status for the interfaces
        {
            Status s;
            s.mode = activeId;
            if (active) s.detailLen = active->writeStatus(s.detail, sizeof(s.detail));
            s.fps = fps;
            xSemaphoreTake(mutex, portMAX_DELAY);
            published = s;
            xSemaphoreGive(mutex);
        }

        // idle timeout: give the display back to the default mode
        if (active && active->yields()) {
            uint16_t timeout = bootIdle ? idleTimeout : settings.get().idle_timeout;
            if (timeout > 0 && now - lastInteraction > (int64_t) timeout * 1000000) {
                ModeId next = modes::find(settings.get().default_mode);
                if (next != kNoMode && next != activeId) {
                    bootIdle = false;
                    switchMode(next, now);
                    lastInteraction = now;   // a fresh round for the default mode
                }
            }
        }

        // wait for the next event (or just the time the mode asked for)
        TickType_t ticks = waitUs > 0 ? (TickType_t) (waitUs / (portTICK_PERIOD_MS * 1000) + 1) : 0;
        if (ticks == 0) ticks = 1;
        if (xQueueReceive(queue, &event, ticks) == pdTRUE) {
            bootIdle = false;
            lastInteraction = esp_timer_get_time();
            dispatch(event, lastInteraction);
            event.destroy();
            // drain the rest so a flood of draw events is handled in one go
            while (xQueueReceive(queue, &event, 0) == pdTRUE) {
                dispatch(event, lastInteraction);
                event.destroy();
            }
        }

        // fps over the last second
        int64_t now2 = esp_timer_get_time();
        if (now2 - fpsWindow > 1000000) {
            fps = frameCounter * 1e6f / (float) (now2 - fpsWindow);
            frameCounter = 0;
            fpsWindow = now2;
        }
    }
}

}  // namespace fd
