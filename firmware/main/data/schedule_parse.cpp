#include "schedule.h"

#include <stdio.h>
#include <string.h>

#include "json_stream.h"

namespace fd::schedule {

namespace {

void copyTruncated(char* dst, size_t len, const char* src) {
    if (len == 0) return;
    size_t n = strlen(src);
    if (n > len - 1) n = len - 1;
    memcpy(dst, src, n);
    dst[n] = 0;
}

// Days since 1970-01-01 from a civil date (Howard Hinnant's algorithm).
int64_t daysFromCivil(int y, int m, int d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned) (y - era * 400);
    const unsigned doy = (153u * (m + (m > 2 ? -3 : 9)) + 2) / 5 + (unsigned) d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int64_t) doe - 719468;
}

int two(const char* s) {
    if (s[0] < '0' || s[0] > '9' || s[1] < '0' || s[1] > '9') return -1;
    return (s[0] - '0') * 10 + (s[1] - '0');
}

// Matches "/data/<index>/<key>", returns the index (or -1) via `key`.
int dataIndex(const char* path, const char** key) {
    if (strncmp(path, "/data/", 6) != 0) return -1;
    const char* p = path + 6;
    if (*p < '0' || *p > '9') return -1;
    int index = 0;
    while (*p >= '0' && *p <= '9') {
        index = index * 10 + (*p - '0');
        if (index > 100000) return -1;
        p++;
    }
    if (*p != '/') return -1;
    *key = p + 1;
    return index;
}

}  // namespace

bool parseIso8601(const char* s, int64_t& epoch) {
    // 2026-12-27T11:00:00[.fff][Z|+01:00|-01:00]
    if (strlen(s) < 16) return false;
    int y = 0;
    for (int i = 0; i < 4; i++) {
        if (s[i] < '0' || s[i] > '9') return false;
        y = y * 10 + (s[i] - '0');
    }
    if (s[4] != '-' || s[7] != '-' || (s[10] != 'T' && s[10] != ' ')) return false;
    int m = two(s + 5);
    int d = two(s + 8);
    int h = two(s + 11);
    int mi = two(s + 14);
    if (m < 1 || m > 12 || d < 1 || d > 31 || h < 0 || h > 23 || mi < 0 || mi > 59) return false;

    int sec = 0;
    const char* p = s + 16;
    if (*p == ':') {
        sec = two(p + 1);
        if (sec < 0) return false;
        p += 3;
    }

    if (*p == '.') {           // fractional seconds
        p++;
        while (*p >= '0' && *p <= '9') p++;
    }

    int64_t offset = 0;
    if (*p == 0 || *p == 'Z') {
        offset = 0;
    } else if (*p == '+' || *p == '-') {
        int oh = two(p + 1);
        int om = p[3] == ':' ? two(p + 4) : two(p + 3);
        if (oh < 0 || om < 0) return false;
        offset = (oh * 3600L + om * 60L) * (*p == '-' ? -1 : 1);
    } else {
        return false;
    }

    epoch = daysFromCivil(y, m, d) * 86400 + h * 3600L + mi * 60L + sec - offset;
    return true;
}

void formatIso8601Utc(int64_t t, char* out, size_t len) {
    time_t tt = (time_t) t;
    struct tm tmv;
    gmtime_r(&tt, &tmv);
    snprintf(out, len, "%04d-%02d-%02dT%02d:%02d:%02dZ", tmv.tm_year + 1900, tmv.tm_mon + 1,
             tmv.tm_mday, tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
}

void shortTime(const char* iso, char* out, size_t len) {
    size_t n = strlen(iso);
    if (n > 16) n = 16;         // "2026-12-27T11:00"
    if (n > len - 1) n = len - 1;
    memcpy(out, iso, n);
    out[n] = 0;
}

// ---- Builder ----

Builder::Builder() : stream_(new JsonStream(&Builder::onValue, this)) {}
Builder::~Builder() { delete stream_; }

void Builder::start(Document document, bool fresh) {
    document_ = document;
    if (fresh) {
        count_ = 0;
        roomCount_ = 0;
        seenCount_ = 0;
    }
    haveCurrent_ = false;
    valid_ = true;
    error_[0] = 0;
    memset(&current_, 0, sizeof(current_));
    stream_->reset();
}

void Builder::flush() {
    if (!haveCurrent_) return;
    haveCurrent_ = false;
    if (document_ == Document::Rooms || current_.name[0] == 0 || current_.startUtc == 0) return;
    store();
}

void Builder::store() {
    if (current_.id[0] != 0) {
        for (size_t i = 0; i < seenCount_; i++) {
            if (strcmp(seenIds_[i], current_.id) == 0) return;   // e.g. running and upcoming
        }
        if (seenCount_ < kMaxTalks) copyTruncated(seenIds_[seenCount_++], sizeof(seenIds_[0]), current_.id);
    }
    copyTruncated(current_.room, sizeof(current_.room), roomName(current_.room));
    if (count_ < kMaxTalks) talks_[count_++] = current_;
}

void Builder::addRoom(const char* id, const char* name) {
    if (roomCount_ >= kMaxTalks || id[0] == 0) return;
    copyTruncated(roomIds_[roomCount_], sizeof(roomIds_[0]), id);
    copyTruncated(roomNames_[roomCount_], sizeof(roomNames_[0]), name);
    roomCount_++;
}

const char* Builder::roomName(const char* id) const {
    for (size_t i = 0; i < roomCount_; i++) {
        if (strcmp(roomIds_[i], id) == 0) return roomNames_[i];
    }
    return "";
}

bool Builder::onValue(void* ctx, const char* path, const char* value) {
    Builder* self = (Builder*) ctx;
    const char* key;
    int index = dataIndex(path, &key);

    if (index < 0) {
        // outside the data array, e.g. {"errors": [{"title": "Unauthenticated", ...}]}
        size_t n = strlen(path);
        if (strncmp(path, "/errors/", 8) == 0 &&
            ((n > 7 && strcmp(path + n - 7, "/detail") == 0) || (n > 6 && strcmp(path + n - 6, "/title") == 0))) {
            copyTruncated(self->error_, sizeof(self->error_), value);
        }
        return true;
    }

    if (self->document_ == Document::Rooms) {
        if (strcmp(key, "id") == 0) copyTruncated(self->current_.id, sizeof(self->current_.id), value);
        else if (strcmp(key, "name") == 0) self->addRoom(self->current_.id, value);
        return true;
    }

    // a new "id" starts the next event object
    if (strcmp(key, "id") == 0 && (!self->haveCurrent_ || strcmp(self->current_.id, value) != 0)) {
        self->flush();
        memset(&self->current_, 0, sizeof(self->current_));
        self->haveCurrent_ = true;
    }
    if (!self->haveCurrent_) return true;

    Talk& t = self->current_;
    if (strcmp(key, "id") == 0) copyTruncated(t.id, sizeof(t.id), value);
    else if (strcmp(key, "name") == 0) copyTruncated(t.name, sizeof(t.name), value);
    else if (strcmp(key, "room_id") == 0) copyTruncated(t.room, sizeof(t.room), value);
    else if (strcmp(key, "schedule_start") == 0) {
        copyTruncated(t.start, sizeof(t.start), value);
        parseIso8601(value, t.startUtc);
    } else if (strcmp(key, "schedule_end") == 0) {
        copyTruncated(t.end, sizeof(t.end), value);
        parseIso8601(value, t.endUtc);
    }
    return true;
}

void Builder::feed(const char* data, size_t len) {
    stream_->feed(data, len);
    if (stream_->failed()) {
        valid_ = false;
        copyTruncated(error_, sizeof(error_), "malformed JSON answer");
    }
}

bool Builder::finish() {
    flush();
    return valid_;
}

size_t Builder::build(int64_t now, Talk* out, size_t max) {
    // insertion sort by start time
    for (size_t i = 1; i < count_; i++) {
        Talk key = talks_[i];
        size_t j = i;
        while (j > 0 && talks_[j - 1].startUtc > key.startUtc) {
            talks_[j] = talks_[j - 1];
            j--;
        }
        talks_[j] = key;
    }

    size_t n = 0;
    for (size_t i = 0; i < count_ && n < max; i++) {
        Talk t = talks_[i];
        t.now = t.startUtc <= now && now < t.endUtc;
        if (!t.now && t.endUtc != 0 && t.endUtc <= now) continue;   // already over
        shortTime(t.start, t.start, sizeof(t.start));
        shortTime(t.end, t.end, sizeof(t.end));
        out[n++] = t;
    }
    return n;
}

}  // namespace fd::schedule
