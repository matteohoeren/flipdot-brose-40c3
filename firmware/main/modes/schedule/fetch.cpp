#include "schedule.h"

#include <string.h>
#include <string>
#include <time.h>

#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include "../../settings.h"
#include "../../version.h"

#define TAG "fahrplan"

namespace fd::schedule {

namespace {

SemaphoreHandle_t mutex = nullptr;
State current = State::Idle;
char errorText[96] = "";
constexpr int64_t kRefetchSeconds = 600;   // ten minutes

int64_t fetchedAtSec = 0;        // unix seconds
Talk talks[kMaxTalks];
size_t talkCount = 0;
bool fetchRunning = false;
time_t lastAttempt = 0;

// after an error, wait before trying again (the token might be missing)
constexpr int64_t kRetryAfterSeconds = 60;

void setError(const char* text) {
    strncpy(errorText, text, sizeof(errorText) - 1);
    errorText[sizeof(errorText) - 1] = 0;
    current = State::Error;
    ESP_LOGW(TAG, "%s", text);
}

// GET `url`, feeds the answer to `builder`.  Returns the HTTP status.
int httpGet(const std::string& url, const std::string& auth, Builder& builder) {
    esp_http_client_config_t config = {};
    config.url = url.c_str();
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.timeout_ms = 15000;
    config.buffer_size = 2048;
    config.buffer_size_tx = 1024;
    config.user_agent = "flipdot-brose/" FD_VERSION;

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == nullptr) return -1;
    if (!auth.empty()) esp_http_client_set_header(client, "Authorization", auth.c_str());

    int status = -1;
    if (esp_http_client_open(client, 0) == ESP_OK) {
        esp_http_client_fetch_headers(client);
        status = esp_http_client_get_status_code(client);
        char buffer[2048];
        int total = 0;
        while (true) {
            int n = esp_http_client_read(client, buffer, sizeof(buffer));
            if (n <= 0) break;
            total += n;
            builder.feed(buffer, (size_t) n);
            if (total > 512 * 1024) {
                setError("answer too large");
                break;
            }
        }
    } else {
        setError("cannot connect");
    }
    esp_http_client_cleanup(client);
    return status;
}

void fetchTask(void*) {
    ESP_LOGI(TAG, "Fetching schedule");
    Settings s = settings.get();

    time_t now = time(nullptr);
    if (now < 1000000000) {
        setError("clock not synchronised yet");
        xSemaphoreTake(mutex, portMAX_DELAY);
        fetchRunning = false;
        xSemaphoreGive(mutex);
        vTaskDelete(nullptr);
        return;
    }

    Builder* builder = new Builder();
    std::string base(s.schedule_url);
    while (!base.empty() && base.back() == '/') base.pop_back();
    std::string auth = s.schedule_token[0] ? std::string("Bearer ") + s.schedule_token : std::string();

    char until[24];
    formatIso8601Utc(now + (int64_t) s.schedule_lookahead * 60, until, sizeof(until));

    bool ok = true;
    int status;
    const char* what = "";

    if (ok) {
        what = "rooms";
        builder->start(Builder::Document::Rooms, true);
        status = httpGet(base + "/rooms/?pageSize=100", auth, *builder);
        if (status != 200 || !builder->finish()) ok = false;
    }
    if (ok) {
        what = "running events";
        builder->start(Builder::Document::Current);
        status = httpGet(base + "/events/?current=true&pageSize=50", auth, *builder);
        if (status != 200 || !builder->finish()) ok = false;
    }
    if (ok) {
        what = "upcoming events";
        builder->start(Builder::Document::Upcoming);
        status = httpGet(base + "/events/?upcoming=true&startBefore=" + until + "&pageSize=100", auth, *builder);
        if (status != 200 || !builder->finish()) ok = false;
    }

    if (ok) {
        Talk* list = new Talk[kMaxTalks];
        size_t n = builder->build((int64_t) now, list, kMaxTalks);
        xSemaphoreTake(mutex, portMAX_DELAY);
        memcpy(talks, list, n * sizeof(Talk));
        delete[] list;
        talkCount = n;
        fetchedAtSec = (int64_t) now;
        errorText[0] = 0;
        current = State::Ok;
        xSemaphoreGive(mutex);
        ESP_LOGI(TAG, "%u talks", (unsigned) n);
    } else {
        std::string message = std::string(what) + ": ";
        if (builder->error()[0]) {
            message += builder->error();
        } else if (status == 401 || status == 403) {
            message += "authentication required, set an API token";
        } else if (status == 404) {
            message += "not found, check the URL";
        } else if (status > 0) {
            message += "HTTP " + std::to_string(status);
        } else {
            message += "no connection";
        }
        xSemaphoreTake(mutex, portMAX_DELAY);
        setError(message.c_str());
        xSemaphoreGive(mutex);
    }

    delete builder;
    xSemaphoreTake(mutex, portMAX_DELAY);
    fetchRunning = false;
    xSemaphoreGive(mutex);
    vTaskDelete(nullptr);
}

}  // namespace

void begin() {
    if (mutex == nullptr) mutex = xSemaphoreCreateMutex();
}

bool busy() {
    return current == State::Busy || fetchRunning;
}

void requestRefresh(bool force) {
    if (mutex == nullptr) return;
    if (!force) {
        // nothing to do while a fetch is running or the data is fresh
        if (fetchRunning || current == State::Busy) return;
        time_t now = time(nullptr);
        if (current == State::Ok && now - fetchedAtSec < kRefetchSeconds) return;
        if (current == State::Error && now - lastAttempt < kRetryAfterSeconds) return;
    }
    xSemaphoreTake(mutex, portMAX_DELAY);
    bool start = !fetchRunning;
    if (start) {
        fetchRunning = true;
        lastAttempt = time(nullptr);
        current = State::Busy;
    }
    xSemaphoreGive(mutex);
    if (start) {
        if (xTaskCreatePinnedToCore(fetchTask, "fahrplan", 8192, nullptr, 3, nullptr, 0) != pdPASS) {
            fetchRunning = false;
            setError("out of memory");
        }
    }
}

State state() {
    return current;
}

const char* error() {
    return errorText;
}

int64_t fetchedAt() {
    return fetchedAtSec;
}

size_t copyTalks(Talk* out, size_t max) {
    if (mutex == nullptr) return 0;
    xSemaphoreTake(mutex, portMAX_DELAY);
    size_t n = talkCount < max ? talkCount : max;
    memcpy(out, talks, n * sizeof(Talk));
    xSemaphoreGive(mutex);
    return n;
}

}  // namespace fd::schedule
