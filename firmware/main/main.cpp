#include <string.h>

#include <esp_event.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_timer.h>

#include "board.h"
#include "buffers/ws2812buffer.h"
#include "chain/chain.h"
#include "controllers/flipdotdisplay.h"
#include "controllers/ws2812controller.h"
#include "data/schedule.h"
#include "drivers/flipdotdriver.h"
#include "drivers/ws2812driver.h"
#include "engine/engine.h"
#include "leds.h"
#include "libs/clock.h"
#include "libs/mdns.h"
#include "libs/nvs.h"
#include "libs/wifi.h"
#include "net/http_server.h"
#include "net/legacy_server.h"
#include "net/servers.h"
#include "settings.h"
#include "version.h"

#define TAG "startup"

using namespace fd;

WS2812Controller* led_ctrl;
WS2812Buffer* ledBuffer;
WS2812Driver* ledDriver;
TaskHandle_t ledTask;

// The configuration output enable keeps the driver outputs disabled; it is
// active low, so pull it up before anything else can drive the registers.
inline void safety_init() {
    gpio_config_t io_conf = {};
    io_conf.intr_type = GPIO_INTR_DISABLE;
    io_conf.mode = GPIO_MODE_OUTPUT;
    io_conf.pin_bit_mask = (uint64_t) 1 << (uint64_t) board::kOeConf;
    gpio_config(&io_conf);
    gpio_set_level(board::kOeConf, 1);
}

void led_task(void*) {
    led_ctrl->readState();
    // the LEDs show their last colour again, keep the interfaces in sync
    color_t* all = ledBuffer->getAll();
    int r = 0, g = 0, b = 0;
    for (size_t i = 0; i < ledBuffer->getLedCount(); i++) {
        r += all[i].brg.red;
        g += all[i].brg.green;
        b += all[i].brg.blue;
    }
    leds::setColor(r / (int) ledBuffer->getLedCount(), g / (int) ledBuffer->getLedCount(),
                   b / (int) ledBuffer->getLedCount());

    TickType_t lastStateSave = xTaskGetTickCount();
    while (true) {
        ledBuffer->executeNext(1000);

        if ((xTaskGetTickCount() - lastStateSave) * portTICK_PERIOD_MS > 20 * 1000) {
            if (led_ctrl->saveStateIfNecessary()) {
                lastStateSave = xTaskGetTickCount();
            }
        }
    }
}

extern "C" void app_main() {
    safety_init();
    ESP_LOGI(TAG, "flipdot-brose " FD_VERSION);

    Nvs::setup();
    settings.load();

    Settings s = settings.get();

    // how this board's modules and the other boards form the display
    layout::setup(s);
    chain::init();

    // flip-dot panel
    flipdot_driver_pins_t pins;
    pins.ser = board::kSrSer;
    pins.serclk = board::kSrClk;
    pins.clr = board::kSrClr;
    pins.rclk_conf = board::kRclkConf;
    pins.rclk_sel = board::kRclkSel;
    pins.oe_conf = board::kOeConf;
    pins.oe_sel = board::kOeSel;
    flipdot_driver_timing_config_t timing;
    timing.set_usecs = 200;
    timing.reset_usecs = 200;
    FlipdotDriver* driver = new FlipdotDriver(layout::kModuleWidth, layout::kModuleHeight, layout::panelsPerBoard(), &pins, &timing);
    FlipdotDisplay* display = new FlipdotDisplay(driver);
    ESP_LOGI(TAG, "Flipdot driver initialized: %d module(s), %d px wide, %d board(s) in total",
             layout::panelsPerBoard(), layout::boardWidth(), layout::boards());

    // addressable LEDs, count and chip type are settings
    LedType ledType = LedType::WS2812;
    parseLedType(s.led_type, ledType);
    ledDriver = new WS2812Driver(board::kLedData, ledType, s.led_count);
    led_ctrl = new WS2812Controller(ledDriver);
    ledBuffer = new WS2812Buffer(led_ctrl, 10);
    leds::init(ledBuffer);
    ESP_LOGI(TAG, "LED driver initialized");

    // networking
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    start_mdns_service(s.hostname);

    Wifi::setup();
    clock::setup();
    clock::applyTimezone(s.timezone);
    schedule::begin();

    // show where to find us until somebody interacts
    char bootText[160];
    if (Wifi::is_ap()) {
        snprintf(bootText, sizeof(bootText), "Join Wi-Fi %s and open http://%s", s.hostname, Wifi::get_ip().c_str());
    } else {
        snprintf(bootText, sizeof(bootText), "%s " FD_VERSION "  http://%s.local  telnet %s", FD_NAME, s.hostname,
                 s.hostname);
    }
    engine.start(display, ModeId::Ticker, bootText, 60);

    chain::startSlaveReceiver();
    http::start();
    legacy::start();
    servers::start(true);
    ESP_LOGI(TAG, "Network services up");

    xTaskCreatePinnedToCore(led_task, "led-task", 4096, nullptr, configMAX_PRIORITIES - 2, &ledTask, 0);

    ESP_LOGI(TAG, "Init sequence done");
}
