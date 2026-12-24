// The template for a mode of your own.  Copy this folder, rename it, and
// replace the dot; docs/MODES.md says what every hook is for.  This file
// shows each of them with the smallest possible body:
//
//   enter(), tick()          the dot, bouncing over the display
//   handle()                 the command that sets the speed
//   textCommands(), command()      `example speed <1-10>`
//   websocketTypes(), websocket()  {"t": "example", "speed": 5}
//   writeStatus(), statusJson()    "example": {"speed": 5} in the state
#include <algorithm>
#include <string.h>

#include "../../engine/engine.h"
#include "../../engine/mode.h"

namespace fd {
namespace {

// What the interfaces show while the mode runs.
struct ExampleStatus {
    int speed = 5;
};

// What an Event::Mode asks of this mode (`b`); `c` carries the value.
enum ExampleAction { Speed = 0 };

constexpr int kMaxSpeed = 10;
constexpr int64_t kStepUs = 400000;    // at speed 1

class ExampleMode : public Mode {
public:
    explicit ExampleMode(int width) : width_(width), x_(width / 2), y_(Frame::kHeight / 2) {}

    void enter(int64_t now, ModeId previous) override {
        (void) previous;   // the mode shown before, kNoMode at boot
        lastStep_ = now;
    }

    // The idle timeout may give the display back to the default mode.
    bool yields() const override { return true; }

    // Paints the whole frame and says when to be called again.
    int tick(int64_t now, Frame& out) override {
        int64_t step = kStepUs / speed_;
        while (now - lastStep_ >= step) {
            lastStep_ += step;
            // one pixel further, and off the border
            x_ += dx_;
            y_ += dy_;
            if (x_ <= 0 || x_ >= width_ - 1) dx_ = -dx_;
            if (y_ <= 0 || y_ >= Frame::kHeight - 1) dy_ = -dy_;
        }
        out.set(x_, y_, true);
        return (int) (lastStep_ + step - now);
    }

    // A command of this mode arrived.  It arrives whether or not the mode
    // is the active one.
    void handle(const Event& e, int64_t now) override {
        (void) now;
        if (e.type != Event::Mode) return;
        switch ((ExampleAction) e.b) {
            case Speed: if (e.c >= 1 && e.c <= kMaxSpeed) speed_ = e.c; break;
            default: break;
        }
    }

    bool hasStatus() const override { return true; }

    // Runs in the engine task; the engine hands the copy to statusJson().
    size_t writeStatus(uint8_t* out, size_t cap) const override {
        if (cap < sizeof(ExampleStatus)) return 0;
        ExampleStatus s;
        s.speed = speed_;
        memcpy(out, &s, sizeof(s));
        return sizeof(s);
    }

    // ---- the interfaces, called from other tasks: only the published
    // status and static data may be read here ----

    const char* const* textCommands() const override {
        static const char* const words[] = {"example", nullptr};
        return words;
    }

    const char* help() const override { return "example speed <1-10>"; }

    // `args[0]` is the command word; build an event, queue it, answer.
    std::string command(const std::vector<std::string>& args, const Session& from) const override {
        (void) from;
        int value;
        if (args.size() == 1) return "example speed " + std::to_string(published(id()).speed) + "\n";
        if (lower(args[1]) != "speed" || !argNo(args, 2, value) || value < 1 || value > kMaxSpeed) {
            return "ERR: example speed <1-10>\n";
        }
        Event e{};
        e.type = Event::Mode;
        e.a = id();
        e.b = Speed;
        e.c = value;
        if (!engine.post(e)) return "ERR: busy\n";
        engine.setMode(id());
        return "example speed " + std::to_string(value) + "\n";
    }

    const char* const* websocketTypes() const override {
        static const char* const types[] = {"example", nullptr};
        return types;
    }

    void websocket(cJSON* json, const Session& from) const override {
        (void) from;
        cJSON* speed = cJSON_GetObjectItemCaseSensitive(json, "speed");
        if (!cJSON_IsNumber(speed)) return;
        Event e{};
        e.type = Event::Mode;
        e.a = id();
        e.b = Speed;
        e.c = std::min(kMaxSpeed, std::max(1, speed->valueint));
        engine.post(e);
    }

    // Adds the mode's part to the "state" message while it is running.
    void statusJson(cJSON* state, const uint8_t* status, size_t len) const override {
        if (len != sizeof(ExampleStatus)) return;
        ExampleStatus s;
        memcpy(&s, status, sizeof(s));
        cJSON* example = cJSON_AddObjectToObject(state, "example");
        cJSON_AddNumberToObject(example, "speed", s.speed);
    }

private:
    // The published status while this mode runs, or the defaults otherwise.
    static ExampleStatus published(ModeId id) {
        ExampleStatus s;
        Status st = engine.getStatus();
        if (st.mode == id && st.detailLen == sizeof(ExampleStatus)) memcpy(&s, st.detail, sizeof(s));
        return s;
    }

    int width_;
    int x_;
    int y_;
    int dx_ = 1;
    int dy_ = 1;
    int speed_ = 5;
    int64_t lastStep_ = 0;
};

}  // namespace

REGISTER_MODE(ExampleMode, example, 90)

}  // namespace fd
