#include "wifi.h"

#include <string.h>

#include <esp_event.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include "nvs.h"
#include "../settings.h"
using fd::settings;

#define TAG "wifi"

namespace {

constexpr int kMaxRetries = 10;
constexpr uint64_t kRetryPeriodUs = 30 * 1000 * 1000;

EventGroupHandle_t statusBits = nullptr;
constexpr EventBits_t BIT_ACTIVE = 0x01;
constexpr EventBits_t BIT_CONNECTED = 0x02;
SemaphoreHandle_t ipSemaphore = nullptr;
esp_ip4_addr_t stationIp = {};
int retries = 0;
bool apMode = false;
esp_timer_handle_t reconnectTimer = nullptr;
wifi_ap_record_t lastRecord = {};

bool loadConfig(wifi_config_t& config) {
    memset(&config, 0, sizeof(config));
    if (esp_wifi_get_config(WIFI_IF_STA, &config) != ESP_OK) return false;
    return config.sta.ssid[0] != 0;
}

void reconnectTimerCallback(void*) {
    if ((xEventGroupGetBits(statusBits) & BIT_ACTIVE) != 0) {
        ESP_LOGI(TAG, "Trying to reconnect ...");
        esp_wifi_connect();
    } else {
        esp_timer_stop(reconnectTimer);
    }
}

void startReconnectTimer() {
    if (esp_timer_is_active(reconnectTimer)) return;
    esp_timer_start_periodic(reconnectTimer, kRetryPeriodUs);
}

void eventHandler(void*, esp_event_base_t base, int32_t id, void* data) {
    if (base == WIFI_EVENT) {
        switch (id) {
            case WIFI_EVENT_STA_START:
                esp_wifi_connect();
                break;
            case WIFI_EVENT_STA_CONNECTED:
                ESP_LOGI(TAG, "Connected");
                esp_timer_stop(reconnectTimer);
                retries = 0;
                break;
            case WIFI_EVENT_STA_DISCONNECTED: {
                wifi_event_sta_disconnected_t* event = (wifi_event_sta_disconnected_t*) data;
                ESP_LOGW(TAG, "Disconnected (reason %d)", event->reason);
                xEventGroupClearBits(statusBits, BIT_CONNECTED);
                xSemaphoreTake(ipSemaphore, portMAX_DELAY);
                stationIp = {};
                xSemaphoreGive(ipSemaphore);
                if ((xEventGroupGetBits(statusBits) & BIT_ACTIVE) != 0) {
                    if (++retries < kMaxRetries) {
                        vTaskDelay(pdMS_TO_TICKS(500));
                        esp_wifi_connect();
                    } else {
                        startReconnectTimer();
                    }
                }
                break;
            }
            default:
                break;
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t* event = (ip_event_got_ip_t*) data;
        xSemaphoreTake(ipSemaphore, portMAX_DELAY);
        stationIp = event->ip_info.ip;
        xSemaphoreGive(ipSemaphore);
        ESP_LOGI(TAG, "Got IP " IPSTR, IP2STR(&event->ip_info.ip));
        xEventGroupSetBits(statusBits, BIT_CONNECTED);
    }
}

}  // namespace

namespace Wifi {

void setup() {
    statusBits = xEventGroupCreate();
    ipSemaphore = xSemaphoreCreateMutex();

    wifi_init_config_t initConfig = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&initConfig));

    wifi_config_t config;
    bool configured = loadConfig(config);
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &eventHandler, nullptr, nullptr));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &eventHandler, nullptr, nullptr));

    esp_timer_create_args_t timerConfig = {};
    timerConfig.callback = reconnectTimerCallback;
    timerConfig.name = "wifi-reconnect";
    ESP_ERROR_CHECK(esp_timer_create(&timerConfig, &reconnectTimer));

    fd::Settings s = fd::settings.get();
    bool active = Nvs::getBit("wifi", "active", true);

    if (configured && active) {
        esp_netif_t* netif = esp_netif_create_default_wifi_sta();
        esp_netif_set_hostname(netif, s.hostname);
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        xEventGroupSetBits(statusBits, BIT_ACTIVE);
    } else {
        ESP_LOGW(TAG, "No Wi-Fi configured, starting access point '%s'", s.hostname);
        esp_netif_t* netif = esp_netif_create_default_wifi_ap();
        esp_netif_set_hostname(netif, s.hostname);
        wifi_config_t ap = {};
        strlcpy((char*) ap.ap.ssid, s.hostname, sizeof(ap.ap.ssid));
        ap.ap.ssid_len = strlen(s.hostname);
        ap.ap.channel = 1;
        ap.ap.max_connection = 4;
        ap.ap.authmode = WIFI_AUTH_OPEN;
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
        apMode = true;
    }

    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_LOGI(TAG, "started (%s)", apMode ? "ap" : "station");
}

string get_ip() {
    char response[16] = "0.0.0.0";
    if (apMode) {
        esp_netif_t* netif = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
        esp_netif_ip_info_t info;
        if (netif && esp_netif_get_ip_info(netif, &info) == ESP_OK) {
            snprintf(response, sizeof(response), IPSTR, IP2STR(&info.ip));
        }
    } else if (ipSemaphore) {
        xSemaphoreTake(ipSemaphore, portMAX_DELAY);
        snprintf(response, sizeof(response), IPSTR, IP2STR(&stationIp));
        xSemaphoreGive(ipSemaphore);
    }
    return response;
}

bool is_ap() {
    return apMode;
}

string get_ssid() {
    wifi_config_t config;
    return loadConfig(config) ? string((char*) config.sta.ssid) : string();
}

bool set_ssid(string ssid) {
    wifi_config_t config;
    loadConfig(config);
    strlcpy((char*) config.sta.ssid, ssid.c_str(), sizeof(config.sta.ssid));
    return esp_wifi_set_config(WIFI_IF_STA, &config) == ESP_OK;
}

string get_pass() {
    wifi_config_t config;
    return loadConfig(config) ? string((char*) config.sta.password) : string();
}

bool set_pass(string pass) {
    wifi_config_t config;
    loadConfig(config);
    if (pass.empty() || pass.size() >= 8) {
        strlcpy((char*) config.sta.password, pass.c_str(), sizeof(config.sta.password));
        return esp_wifi_set_config(WIFI_IF_STA, &config) == ESP_OK;
    }
    return false;
}

bool enable() {
    if (apMode) return false;
    if (is_enabled()) return true;
    Nvs::lock();
    Nvs::setBit("wifi", "active", true);
    Nvs::commit();
    Nvs::unlock();
    if (esp_wifi_start() == ESP_OK) {
        xEventGroupSetBits(statusBits, BIT_ACTIVE);
        return true;
    }
    return false;
}

bool disable() {
    if (apMode) return false;
    if (!is_enabled()) return true;
    xEventGroupClearBits(statusBits, BIT_ACTIVE);
    esp_timer_stop(reconnectTimer);
    esp_wifi_disconnect();
    xEventGroupClearBits(statusBits, BIT_CONNECTED);
    Nvs::lock();
    Nvs::setBit("wifi", "active", false);
    Nvs::commit();
    Nvs::unlock();
    if (esp_wifi_stop() == ESP_OK) return true;
    xEventGroupSetBits(statusBits, BIT_ACTIVE);
    return false;
}

bool is_enabled() {
    return apMode || (xEventGroupGetBits(statusBits) & BIT_ACTIVE) != 0;
}

bool is_connected() {
    return apMode || (xEventGroupGetBits(statusBits) & BIT_CONNECTED) != 0;
}

int rssi() {
    if (apMode || esp_wifi_sta_get_ap_info(&lastRecord) != ESP_OK) return 0;
    return lastRecord.rssi;
}

vector<Network> scan() {
    vector<Network> result;
    if (apMode || !is_enabled()) return result;

    wifi_scan_config_t config = {};
    config.show_hidden = false;
    if (esp_wifi_scan_start(&config, true) != ESP_OK) return result;

    uint16_t count = 0;
    esp_wifi_scan_get_ap_num(&count);
    if (count == 0) return result;
    if (count > 24) count = 24;

    wifi_ap_record_t records[24];
    ESP_ERROR_CHECK(esp_wifi_scan_get_ap_records(&count, records));
    for (int i = 0; i < count; i++) {
        Network network;
        network.ssid = string((char*) records[i].ssid);
        network.rssi = records[i].rssi;
        network.secured = records[i].authmode != WIFI_AUTH_OPEN;
        result.push_back(network);
    }
    // strongest first
    for (size_t i = 1; i < result.size(); i++) {
        Network key = result[i];
        size_t j = i;
        while (j > 0 && result[j - 1].rssi < key.rssi) {
            result[j] = result[j - 1];
            j--;
        }
        result[j] = key;
    }
    return result;
}

void reconnect() {
    if (apMode) {
        // leave access point mode with the next start
        esp_restart();
        return;
    }
    retries = 0;
    xEventGroupSetBits(statusBits, BIT_ACTIVE);
    Nvs::lock();
    Nvs::setBit("wifi", "active", true);
    Nvs::commit();
    Nvs::unlock();
    esp_wifi_disconnect();
    esp_wifi_connect();
}

}  // namespace Wifi
