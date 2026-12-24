#include <esp_random.h>

#include "../../engine/engine.h"
#include "../../engine/mode.h"
#include "../../layout.h"

namespace fd {
namespace {

// A shared canvas: everybody draws on the same picture.  Also the target of
// the legacy binary protocol (show bitset, set pixel, scroll).
class CanvasMode : public Mode {
public:
    explicit CanvasMode(int width) : canvas_(width, storage_), cursorX_(width / 2) {}

    bool yields() const override { return true; }

    int tick(int64_t now, Frame& out) override {
        out.copyFrom(canvas_);
        // blinking cursor for terminal drawing, drawn inverted so it is
        // visible on both lit and dark pixels
        if (now < cursorVisible_ && ((now / kCursorBlinkUs) & 1) == 0) {
            out.set(cursorX_, cursorY_, !canvas_.get(cursorX_, cursorY_));
        }
        return now < cursorVisible_ ? kCursorBlinkUs / 2 : kIdlePoll;
    }

    void handle(const Event& e, int64_t now) override {
        switch (e.type) {
            case Event::Pixel:
                canvas_.set(e.a, e.b, e.c != 0);
                break;

            case Event::CanvasAction:
                switch (e.a) {
                    case Event::CanvasClear: canvas_.clear(); break;
                    case Event::CanvasFill: canvas_.fill(); break;
                    case Event::CanvasInvert: canvas_.invert(); break;
                    case Event::CanvasRandom: randomize(); break;
                }
                break;

            case Event::LegacyFrame: {
                BitArray* bits = (BitArray*) e.ptr;
                uint8_t buffer[layout::kMaxFrameBytes];
                bits->copy_to(buffer, sizeof(buffer));
                delete bits;
                // a legacy client describes this board's modules, which sit
                // at the board's position in the virtual display
                int offset = (layout::address() - 1) * layout::boardWidth();
                for (int x = 0; x < layout::boardWidth() && offset + x < canvas_.width; x++) {
                    for (int b = 0; b < Frame::kHeight / 8; b++) {
                        canvas_.bits[(offset + x) * 2 + b] = buffer[x * 2 + b];
                    }
                }
                break;
            }

            case Event::LegacyScroll: {
                std::vector<uint16_t>* data = (std::vector<uint16_t>*) e.ptr;
                uint16_t column = 0;
                for (size_t g = 0; g < data->size() && g < Frame::kHeight / 8; g++) {
                    uint16_t entry = (*data)[g];
                    uint8_t mask = entry >> 8;
                    uint8_t value = entry & 0xFF;
                    column = (uint16_t) ((column & ~(mask << (8 * g))) | (value << (8 * g)));
                }
                delete data;
                canvas_.scrollLeft((uint8_t) column);
                break;
            }

            case Event::Pen:
                penDown_ = e.a != 0;
                cursorVisible_ = now + kCursorTimeout;
                break;

            case Event::Move: {
                int nx = cursorX_ + e.a;
                int ny = cursorY_ + e.b;
                if (nx < 0) nx = 0;
                if (ny < 0) ny = 0;
                if (nx >= canvas_.width) nx = canvas_.width - 1;
                if (ny >= Frame::kHeight) ny = Frame::kHeight - 1;
                if (penDown_) drawLine(canvas_, cursorX_, cursorY_, nx, ny, true);
                cursorX_ = nx;
                cursorY_ = ny;
                cursorVisible_ = now + kCursorTimeout;
                break;
            }

            case Event::CursorTo:
                cursorX_ = std::min(std::max(e.a, 0), canvas_.width - 1);
                cursorY_ = std::min(std::max(e.b, 0), Frame::kHeight - 1);
                cursorVisible_ = now + kCursorTimeout;
                break;

            default:
                break;
        }
    }

    // ---- commands: draw, pen, move, cursor ----

    const char* const* textCommands() const override {
        static const char* const words[] = {"draw", "pen", "move", "cursor", nullptr};
        return words;
    }

    const char* const* websocketTypes() const override {
        static const char* const types[] = {"draw", "canvas", nullptr};
        return types;
    }

    const char* help() const override {
        return "draw <x> <y> <0|1>   draw clear|fill|invert|random\n"
               "pen up|down   move <dx> <dy>   cursor <x> <y>";
    }

    std::string command(const std::vector<std::string>& args, const Session& from) const override {
        // the first word is the command; the engine switches to the canvas
        // itself when a drawing event arrives from another mode
        const std::string& cmd = args[0];
        Event e{};
        e.session = from;
        int x;
        if (cmd == "draw") {
            if (args.size() == 4 && parseInt(args[1], x)) {
                int y, v;
                if (!parseInt(args[2], y) || !parseInt(args[3], v)) return "ERR: draw <x> <y> <0|1>\n";
                return engine.setPixel(x, y, v != 0) ? "ok\n" : "ERR: busy\n";
            }
            if (args.size() == 2) {
                std::string action = lower(args[1]);
                e.a = action == "clear" ? Event::CanvasClear : action == "fill" ? Event::CanvasFill
                        : action == "invert" ? Event::CanvasInvert : action == "random" ? Event::CanvasRandom : -1;
                if (e.a < 0) return "ERR: draw clear|fill|invert|random\n";
                e.type = Event::CanvasAction;
                return engine.post(e) ? "ok\n" : "ERR: busy\n";
            }
            return "ERR: draw <x> <y> <0|1> | draw clear|fill|invert|random\n";
        }
        if (cmd == "pen") {
            if (args.size() != 2) return "ERR: pen up|down\n";
            e.type = Event::Pen;
            e.a = lower(args[1]) == "down" ? 1 : 0;
            return engine.post(e) ? "ok\n" : "ERR: busy\n";
        }
        if (cmd == "move") {
            int dy;
            if (!argNo(args, 1, x) || !argNo(args, 2, dy)) return "ERR: move <dx> <dy>\n";
            e.type = Event::Move;
            e.a = x;
            e.b = dy;
            return engine.post(e) ? "ok\n" : "ERR: busy\n";
        }
        // cursor
        int y;
        if (!argNo(args, 1, x) || !argNo(args, 2, y)) return "ERR: cursor <x> <y>\n";
        e.type = Event::CursorTo;
        e.a = x;
        e.b = y;
        return engine.post(e) ? "ok\n" : "ERR: busy\n";
    }

    void websocket(cJSON* json, const Session& from) const override {
        (void) from;
        cJSON* type = cJSON_GetObjectItemCaseSensitive(json, "t");
        if (!cJSON_IsString(type)) return;
        if (!strcmp(type->valuestring, "draw")) {
            cJSON* points = cJSON_GetObjectItemCaseSensitive(json, "pts");
            if (!cJSON_IsArray(points)) return;
            // points are [x, y, v] triples
            for (cJSON* point = points->child; point; point = point->next) {
                cJSON* x = point->child;
                cJSON* y = x ? x->next : nullptr;
                cJSON* v = y ? y->next : nullptr;
                if (cJSON_IsNumber(x) && cJSON_IsNumber(y) && cJSON_IsNumber(v)) {
                    engine.setPixel(x->valueint, y->valueint, v->valueint != 0);
                }
            }
        } else if (!strcmp(type->valuestring, "canvas")) {
            cJSON* action = cJSON_GetObjectItemCaseSensitive(json, "action");
            if (!cJSON_IsString(action)) return;
            std::string a = lower(action->valuestring);
            Event e{};
            e.a = a == "clear" ? Event::CanvasClear : a == "fill" ? Event::CanvasFill
                    : a == "invert" ? Event::CanvasInvert : a == "random" ? Event::CanvasRandom : -1;
            if (e.a < 0) return;
            e.type = Event::CanvasAction;
            engine.post(e);
        }
    }

private:
    static constexpr int64_t kCursorBlinkUs = 500000;
    static constexpr int64_t kCursorTimeout = 10000000;
    static constexpr int kIdlePoll = 200000;

    void randomize() {
        for (size_t i = 0; i < canvas_.size; i++) canvas_.bits[i] = (uint8_t) esp_random();
    }

    uint8_t storage_[layout::kMaxFrameBytes];
    Frame canvas_;
    int cursorX_ = 0;
    int cursorY_ = Frame::kHeight / 2;
    bool penDown_ = false;
    int64_t cursorVisible_ = 0;
};

}  // namespace

REGISTER_MODE(CanvasMode, canvas, 20, "draw")

}  // namespace fd
