#include "clock.h"

#include <esp_log.h>
#include <esp_sntp.h>

#define TAG "clock"

namespace fd::clock {

time_t boot = 0;

void syncNotification(struct timeval* tv) {
    if (boot == 0) boot = tv->tv_sec;
    time_t now;
    time(&now);
    struct tm tmv;
    gmtime_r(&now, &tmv);
    ESP_LOGI(TAG, "Time synchronised: %04d-%02d-%02d %02d:%02d UTC", tmv.tm_year + 1900, tmv.tm_mon + 1,
             tmv.tm_mday, tmv.tm_hour, tmv.tm_min);
}

void applyTimezone(const char* tz) {
    if (tz == nullptr || tz[0] == 0) tz = "UTC0";
    setenv("TZ", tz, 1);
    tzset();
    ESP_LOGI(TAG, "Time zone: %s", tz);
}

void setup() {
    applyTimezone("UTC0");
    sntp_set_time_sync_notification_cb(syncNotification);
    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_init();
}

bool synced() {
    time_t now;
    time(&now);
    return now > 1000000000;
}

time_t bootWallClock() {
    time_t now;
    time(&now);
    return boot == 0 ? now : boot;
}

}  // namespace fd::clock
