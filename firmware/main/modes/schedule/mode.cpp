#include <stdio.h>
#include <string.h>
#include <time.h>

#include <esp_http_server.h>
#include <esp_log.h>
#include <esp_timer.h>

#include "../../engine/engine.h"
#include "../../engine/mode.h"
#include "../../gfx/text.h"
#include "../../layout.h"
#include "../../net/http_server.h"
#include "schedule.h"

namespace fd {

namespace {

constexpr int64_t kStepUs = 40000;        // 25 px/s, as far as the dots allow
constexpr int64_t kLead = 400000;
constexpr int64_t kPause = 1200000;
constexpr int64_t kHold = 6000000;        // a talk whose lines fit stays this long
constexpr int64_t kCheckInterval = 2000000;
constexpr size_t kMaxTalks = 10;
constexpr int kLineHeight = 7;            // the 7 dot font, two of them fit on a module

// One entry of the rotation.  On two or more modules the top line says when
// and where, the bottom line is the title; on a single module both scroll by
// as one line.
struct Entry {
    char top[64];
    char title[96];
};

const Entry kLoading = {"FAHRPLAN", "Loading ..."};

// Shows what is running and what comes next.  The talks come from
// data/schedule, which fetches them in the background.
//
// The layout follows the size of the display:
//   one module    one line of the 7 dot font per talk, scrolling:
//                 "NOW 11:00 Saal 1: Title"
//   two or more   two lines of the 7 dot font per talk:
//                 "NOW 11:00 SAAL 1" above the title.  A line that fits
//                 stays where it is, a longer line scrolls; both lines end
//                 their pass together so the next talk starts on a blank
//                 display.
class ScheduleMode : public Mode {
public:
    explicit ScheduleMode(int width)
        : width_(width), twoLines_(width >= 2 * layout::kModuleWidth) {
        schedule::begin();
    }

    void enter(int64_t now, ModeId previous) override {
        (void) previous;
        lastFetched_ = -1;
        index_ = 0;
        start_ = now + kLead;
        check(now);
        measure();
    }

    int tick(int64_t now, Frame& out) override {
        if (now - lastCheck_ > kCheckInterval) check(now);

        const Entry& entry = count_ ? entries_[index_ % count_] : kLoading;
        int64_t elapsed = now - start_;
        bool scrolling = false;
        if (elapsed > 0) {
            if (elapsed >= duration_) {
                // shown long enough: next talk after a short pause
                index_++;
                start_ = now + kPause;
                measure();
            } else {
                scrolling = draw(out, entry, elapsed);
            }
        }

        // wake up for the next pixel step, the end of the hold time or the
        // end of a pause
        int64_t next;
        if (elapsed < 0) {
            next = start_;
        } else if (scrolling) {
            next = start_ + ((elapsed - kLead) / kStepUs + 1) * kStepUs + kLead;
        } else {
            next = start_ + duration_;
        }
        int64_t wait = next - now;
        if (wait < 1000) wait = 1000;
        return (int) wait;
    }

    // ---- interfaces: fahrplan ... and /api/schedule ----

    const char* const* textCommands() const override {
        static const char* const words[] = {"fahrplan", "schedule", nullptr};
        return words;
    }

    const char* help() const override {
        return "fahrplan [refresh|url <url>|token <token>|lookahead <min>]";
    }

    std::string command(const std::vector<std::string>& args, const Session& from) const override {
        (void) from;
        if (args.size() == 1) return statusText();
        std::string action = lower(args[1]);
        Settings s = settings.get();
        int value;
        if (action == "refresh") {
            schedule::requestRefresh();
            return "loading ...\n";
        } else if (action == "url") {
            if (args.size() < 3) return "ERR: fahrplan url <url>\n";
            strlcpy(s.schedule_url, join(args, 2).c_str(), sizeof(s.schedule_url));
        } else if (action == "token") {
            if (args.size() < 3) return "ERR: fahrplan token <token>\n";
            strlcpy(s.schedule_token, args[2].c_str(), sizeof(s.schedule_token));
        } else if (action == "lookahead") {
            if (!argNo(args, 2, value) || value < 5 || value > 240) return "ERR: fahrplan lookahead <5-240 minutes>\n";
            s.schedule_lookahead = (uint8_t) value;
        } else {
            return "ERR: fahrplan refresh|url|token|lookahead\n";
        }
        settings.set(s);
        return "saved\n";
    }

    // The talk list for the web UI.  GET asks for a refresh unless the data
    // is fresh, POST insists on one.
    void registerRest(void* handle) const override {
        // entries are {uri, method, handler, ctx, is_websocket, handle_ws_control_frames, subprotocol}
        const httpd_uri_t uris[] = {
            {"/api/schedule", HTTP_GET, restSchedule, (void*) this, false, false, nullptr},
            {"/api/schedule/refresh", HTTP_POST, restRefresh, (void*) this, false, false, nullptr},
        };
        for (const httpd_uri_t& uri : uris) {
            esp_err_t err = httpd_register_uri_handler((httpd_handle_t) handle, &uri);
            if (err != ESP_OK) ESP_LOGW("fahrplan", "cannot register %s: %s", uri.uri, esp_err_to_name(err));
        }
    }

private:
    static esp_err_t restSchedule(httpd_req_t* req) {
        schedule::requestRefresh();
        cJSON* json = cJSON_CreateObject();
        const char* state = schedule::state() == schedule::State::Ok ? "ok"
                          : schedule::state() == schedule::State::Busy ? "busy"
                          : schedule::state() == schedule::State::Error ? "error" : "idle";
        cJSON_AddStringToObject(json, "state", state);
        cJSON_AddStringToObject(json, "error", schedule::error());
        cJSON_AddNumberToObject(json, "fetched_at", (double) schedule::fetchedAt());
        cJSON* events = cJSON_AddArrayToObject(json, "events");
        schedule::Talk talks[24];
        size_t n = schedule::copyTalks(talks, 24);
        for (size_t i = 0; i < n; i++) {
            cJSON* talk = cJSON_CreateObject();
            cJSON_AddStringToObject(talk, "name", talks[i].name);
            cJSON_AddStringToObject(talk, "room", talks[i].room);
            cJSON_AddStringToObject(talk, "start", talks[i].start);
            cJSON_AddStringToObject(talk, "end", talks[i].end);
            cJSON_AddBoolToObject(talk, "now", talks[i].now);
            cJSON_AddItemToArray(events, talk);
        }
        http::sendJson(req, json);
        return ESP_OK;
    }

    static esp_err_t restRefresh(httpd_req_t* req) {
        schedule::requestRefresh(true);
        return restSchedule(req);
    }

    // `fahrplan` without arguments: the fetch state and the next talks
    static std::string statusText() {
        schedule::State state = schedule::state();
        switch (state) {
            case schedule::State::Idle: return "fahrplan: idle, 'fahrplan refresh' to load\n";
            case schedule::State::Busy: return "fahrplan: loading ...\n";
            case schedule::State::Error: return std::string("fahrplan: ") + schedule::error() + "\n";
            case schedule::State::Ok: break;
        }
        schedule::Talk talks[8];
        size_t n = schedule::copyTalks(talks, 8);
        std::string result = "fahrplan: fetched " + std::to_string((long long) (time(nullptr) - schedule::fetchedAt())) +
                             " s ago, next " + std::to_string(n) + " talks\n";
        for (size_t i = 0; i < n; i++) {
            result += std::string(talks[i].now ? "NOW  " : "NEXT ") + (talks[i].start + 11) + " " + talks[i].room +
                      ": " + talks[i].name + "\n";
        }
        return result;
    }

    // Draws the current entry at `elapsed` since its start, returns whether
    // anything on the display is still moving.
    bool draw(Frame& out, const Entry& entry, int64_t elapsed) {
        const text::Font& font = text::flip7();
        if (!twoLines_) {
            char line[176];
            single(entry, line, sizeof(line));
            int w = text::width(font, line);
            int x = width_ - (int) ((elapsed - kLead) / kStepUs);
            if (x <= width_) text::draw(out, font, x, (Frame::kHeight - kLineHeight) / 2, line);
            return x + w >= 0;
        }
        bool moving = false;
        int64_t pass = elapsed - kLead;
        moving |= drawLine(out, font, entry.top, 1, pass);
        moving |= drawLine(out, font, entry.title, Frame::kHeight - kLineHeight - 1, pass);
        return moving;
    }

    // One line of the two line layout: centred when it fits, otherwise it
    // crosses the display in `scrollUs` however long it is.
    bool drawLine(Frame& out, const text::Font& font, const char* s, int y, int64_t pass) {
        int w = text::width(font, s);
        if (w == 0) return false;
        if (w <= width_) {
            if (pass >= 0) text::drawCentred(out, font, y, s);
            return false;
        }
        if (pass < 0) return true;
        int x = width_ - (int) (pass * (width_ + w) / scrollUs_);
        text::draw(out, font, x, y, s);
        return x + w >= 0;
    }

    // The one line layout joins when/where and title, status messages stay
    // as they are.
    static void single(const Entry& entry, char* out, size_t len) {
        if (!strcmp(entry.top, "FAHRPLAN")) snprintf(out, len, "%s", entry.title);
        else snprintf(out, len, "%s: %s", entry.top, entry.title);
    }

    void check(int64_t now) {
        lastCheck_ = now;
        schedule::requestRefresh();

        int64_t fetched = schedule::fetchedAt();
        schedule::State state = schedule::state();
        if (fetched == lastFetched_ && state == lastState_) return;
        lastFetched_ = fetched;
        lastState_ = state;
        compose();
        // start over with the new list, but without cutting off a line
        if (count_ && index_ >= count_) index_ = 0;
        measure();
    }

    void add(const char* top, const char* title) {
        if (count_ >= kMaxTalks) return;
        Entry& entry = entries_[count_++];
        text::sanitize(top, entry.top, sizeof(entry.top));
        text::sanitize(title, entry.title, sizeof(entry.title));
    }

    void compose() {
        count_ = 0;
        schedule::State state = schedule::state();

        if (state == schedule::State::Error) {
            char buffer[96];
            snprintf(buffer, sizeof(buffer), "Error: %s", schedule::error());
            add("FAHRPLAN", buffer);
        } else if (state != schedule::State::Ok) {
            add("FAHRPLAN", "Loading ...");
        } else {
            schedule::Talk talks[16];
            size_t n = schedule::copyTalks(talks, 16);
            if (n == 0) {
                Settings s = settings.get();
                char buffer[96];
                snprintf(buffer, sizeof(buffer), "Nothing in the next %u min", s.schedule_lookahead);
                add("FAHRPLAN", buffer);
            }
            for (size_t i = 0; i < n && count_ < kMaxTalks; i++) {
                // "NOW 11:00 Saal 1" above the title
                char time[8];
                strlcpy(time, talks[i].start + 11, sizeof(time));
                char top[64];
                snprintf(top, sizeof(top), "%s %s%s%s", talks[i].now ? "NOW" : "NEXT", time,
                         talks[i].room[0] ? " " : "", talks[i].room);
                add(top, talks[i].name);
            }
        }
        if (count_ == 0) add("FAHRPLAN", "Loading ...");
    }

    // How long the current entry stays on the display.
    void measure() {
        const Entry& entry = count_ ? entries_[index_ % count_] : kLoading;
        const text::Font& font = text::flip7();
        if (!twoLines_) {
            char line[176];
            single(entry, line, sizeof(line));
            scrollUs_ = (width_ + text::width(font, line)) * kStepUs;
            duration_ = kLead + scrollUs_;
            return;
        }
        int top = text::width(font, entry.top);
        int title = text::width(font, entry.title);
        int longest = top > title ? top : title;
        if (longest <= width_) {
            scrollUs_ = 0;
            duration_ = kLead + kHold;
        } else {
            scrollUs_ = (width_ + longest) * kStepUs;
            duration_ = kLead + scrollUs_;
        }
    }

    int width_;
    bool twoLines_;
    Entry entries_[kMaxTalks] = {};
    size_t count_ = 0;
    size_t index_ = 0;
    int64_t start_ = 0;
    int64_t scrollUs_ = 0;
    int64_t duration_ = kLead + kHold;
    int64_t lastCheck_ = 0;
    int64_t lastFetched_ = -1;
    schedule::State lastState_ = schedule::State::Idle;
};

}  // namespace

REGISTER_MODE(ScheduleMode, schedule, 50, "fahrplan")

}  // namespace fd
