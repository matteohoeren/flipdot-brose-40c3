#include "settings.h"

#include <string.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "libs/nvs.h"
#include "drivers/ws2812driver.h"
#include "version.h"

#define TAG "settings"

namespace fd {

SettingsStore settings;

namespace {

constexpr const char* kPage = "app";
constexpr const char* kKey = "settings";
constexpr uint16_t kVersion = 1;

void copyString(char* dst, size_t len, const char* src) {
    if (len == 0) return;
    strncpy(dst, src ? src : "", len - 1);
    dst[len - 1] = 0;
}

bool isTransition(const char* s) {
    return strcmp(s, "ltr") == 0 || strcmp(s, "rtl") == 0 || strcmp(s, "random") == 0 ||
           strcmp(s, "down") == 0 || strcmp(s, "up") == 0;
}

}  // namespace

bool parseMode(const char* name, ModeId& out) {
    if (name == nullptr) return false;
    if (!strcasecmp(name, "ticker") || !strcasecmp(name, "text")) { out = ModeId::Ticker; return true; }
    if (!strcasecmp(name, "canvas") || !strcasecmp(name, "draw")) { out = ModeId::Canvas; return true; }
    if (!strcasecmp(name, "life") || !strcasecmp(name, "game")) { out = ModeId::Life; return true; }
    if (!strcasecmp(name, "pong")) { out = ModeId::Pong; return true; }
    if (!strcasecmp(name, "schedule") || !strcasecmp(name, "fahrplan")) { out = ModeId::Schedule; return true; }
    if (!strcasecmp(name, "clock")) { out = ModeId::Clock; return true; }
    return false;
}

const char* modeName(ModeId mode) {
    switch (mode) {
        case ModeId::Ticker: return "ticker";
        case ModeId::Canvas: return "canvas";
        case ModeId::Life: return "life";
        case ModeId::Pong: return "pong";
        case ModeId::Schedule: return "schedule";
        case ModeId::Clock: return "clock";
    }
    return "?";
}

void SettingsStore::validate(Settings& s) {
    s.hostname[sizeof(s.hostname) - 1] = 0;
    s.default_mode[sizeof(s.default_mode) - 1] = 0;
    s.transition[sizeof(s.transition) - 1] = 0;
    s.schedule_url[sizeof(s.schedule_url) - 1] = 0;
    s.schedule_token[sizeof(s.schedule_token) - 1] = 0;

    if (s.hostname[0] == 0) copyString(s.hostname, sizeof(s.hostname), "flipdot-km");

    ModeId mode;
    if (!parseMode(s.default_mode, mode)) copyString(s.default_mode, sizeof(s.default_mode), "life");

    if (s.flip_speed < 100) s.flip_speed = 100;
    if (s.flip_speed > 5000) s.flip_speed = 5000;

    if (!isTransition(s.transition)) copyString(s.transition, sizeof(s.transition), "ltr");

    if (strcasecmp(s.topology, "rs485") != 0 && strcasecmp(s.topology, "module") != 0) {
        copyString(s.topology, sizeof(s.topology), "module");
    }
    if (s.panels < 1) s.panels = 1;
    if (s.panels > 8) s.panels = 8;
    if (s.chain_count < 1) s.chain_count = 1;
    if (s.chain_count > 8) s.chain_count = 8;
    if (s.chain_addr < 1) s.chain_addr = 1;
    if (s.chain_addr > s.chain_count) s.chain_addr = s.chain_count;

    if (s.schedule_lookahead < 5) s.schedule_lookahead = 5;
    if (s.schedule_lookahead > 240) s.schedule_lookahead = 240;

    s.led_type[sizeof(s.led_type) - 1] = 0;
    s.timezone[sizeof(s.timezone) - 1] = 0;
    if (s.timezone[0] == 0) copyString(s.timezone, sizeof(s.timezone), "UTC0");
    LedType ledType;
    if (!parseLedType(s.led_type, ledType)) copyString(s.led_type, sizeof(s.led_type), "ws2812");
    if (s.led_count < 1) s.led_count = 1;
    if (s.led_count > 300) s.led_count = 300;
}

void SettingsStore::load() {
    if (mutex == nullptr) mutex = xSemaphoreCreateMutex();
    Settings loaded;
    bool ok = false;

    if (Nvs::lock()) {
        size_t size = sizeof(loaded);
        Nvs::getBlob(kPage, kKey, &loaded, &size);
        Nvs::unlock();
        ok = size == sizeof(loaded) && loaded.version == kVersion;
    }

    if (ok) {
        current = loaded;
    } else {
        ESP_LOGI(TAG, "No valid stored settings, using defaults");
    }
    validate(current);
    setTickerText("FLIPDOT");
}

Settings SettingsStore::get() {
    Settings copy;
    xSemaphoreTake((SemaphoreHandle_t) mutex, portMAX_DELAY);
    copy = current;
    xSemaphoreGive((SemaphoreHandle_t) mutex);
    return copy;
}

bool SettingsStore::set(const Settings& s) {
    Settings next = s;
    validate(next);

    bool ok;
    xSemaphoreTake((SemaphoreHandle_t) mutex, portMAX_DELAY);
    current = next;
    xSemaphoreGive((SemaphoreHandle_t) mutex);

    if (Nvs::lock()) {
        ok = Nvs::setBlob(kPage, kKey, &next, sizeof(next));
        ok = Nvs::commit() && ok;
        Nvs::unlock();
    } else {
        ok = false;
    }
    if (!ok) ESP_LOGE(TAG, "Could not write settings to NVS");
    return ok;
}

void SettingsStore::setTickerText(const char* text) {
    xSemaphoreTake((SemaphoreHandle_t) mutex, portMAX_DELAY);
    copyString(ticker, sizeof(ticker), text);
    xSemaphoreGive((SemaphoreHandle_t) mutex);
}

void SettingsStore::getTickerText(char* out, size_t len) {
    xSemaphoreTake((SemaphoreHandle_t) mutex, portMAX_DELAY);
    copyString(out, len, ticker);
    xSemaphoreGive((SemaphoreHandle_t) mutex);
}

}  // namespace fd
