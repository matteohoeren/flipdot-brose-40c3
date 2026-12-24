#pragma once

#include <stdint.h>
#include <stddef.h>
#include <time.h>

namespace fd {
class JsonStream;
}

namespace fd::schedule {

constexpr int kMaxTalks = 40;

struct Talk {
    char id[40];
    char name[96];
    char room[32];
    char start[20];     // local time as sent by the API, e.g. 2026-12-27T11:00
    char end[20];
    int64_t startUtc = 0;
    int64_t endUtc = 0;
    bool now = false;
};

enum class State : uint8_t { Idle = 0, Busy, Ok, Error };

// ---- pure helpers (unit tested on the host) ----

// "2026-12-27T11:00:00+01:00" or "...Z" -> UTC epoch seconds.
bool parseIso8601(const char* s, int64_t& epoch);

// Formats `t` as "2026-12-27T10:00:00Z" (needed for API filters).
void formatIso8601Utc(int64_t t, char* out, size_t len);

// Truncates an ISO timestamp to "2026-12-27T11:00".
void shortTime(const char* iso, char* out, size_t len);

// Collects talks from the three API answers (rooms, current, upcoming).
// Feed every HTTP body through `feed()`; call `finish()` after the last byte
// of a document.  Paths follow the API v2 of api.events.ccc.de.
class Builder {
public:
    enum class Document : uint8_t { Rooms = 0, Current, Upcoming };

    Builder();
    ~Builder();

    // `fresh` wipes rooms, talks and the duplicate list; the three documents
    // of one fetch are chained with fresh = false so rooms carry over.
    void start(Document document, bool fresh = false);
    void feed(const char* data, size_t len);
    bool finish();       // false if the answer was not valid JSON
    const char* error() const { return error_; }   // message from an API error document

    // Builds the talk list; `now` decides which talks are running.
    size_t build(int64_t now, Talk* out, size_t max);

private:
    Document document_ = Document::Rooms;
    Talk current_;
    bool haveCurrent_ = false;
    Talk talks_[kMaxTalks];
    size_t count_ = 0;
    char roomIds_[kMaxTalks][40];
    char roomNames_[kMaxTalks][32];
    size_t roomCount_ = 0;
    char seenIds_[kMaxTalks][40];
    size_t seenCount_ = 0;
    bool valid_ = true;
    char error_[96];
    JsonStream* stream_;

    void addRoom(const char* id, const char* name);
    void flush();
    const char* roomName(const char* id) const;
    void store();
    static bool onValue(void* ctx, const char* path, const char* value);
};

// ---- the fetcher running on the ESP ----

void begin();
// Starts a fetch unless one is running or the data is fresh; `force`
// always fetches.  Cheap, may be called often.
void requestRefresh(bool force = false);
State state();
const char* error();            // empty when there is no error
int64_t fetchedAt();
size_t copyTalks(Talk* out, size_t max);
bool busy();

}  // namespace fd::schedule
