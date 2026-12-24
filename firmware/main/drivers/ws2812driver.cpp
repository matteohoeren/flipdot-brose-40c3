#include "ws2812driver.h"

#include <string.h>
#include <algorithm>

#include <esp_log.h>

#define TAG "ws2812-driver"

namespace {

// The RMT runs at 20 MHz, so all timings are in units of 50 ns.
struct Chip {
    uint8_t bytesPerLed;
    uint8_t order[4];        // wire order: 0 = red, 1 = green, 2 = blue, 3 = white
    uint16_t t0h, t0l;       // a zero bit: high / low time
    uint16_t t1h, t1l;       // a one bit
};

//              bytes  wire order        T0H  T0L  T1H  T1L   (nanoseconds)
constexpr Chip kChips[] = {
    {3, {1, 0, 2, 0},   7, 18, 16,  9},   // WS2812:  350  900  800  450
    {3, {0, 1, 2, 0},  10, 40, 24, 26},   // WS2811:  500 2000 1200 1300
    {4, {1, 0, 2, 3},   6, 18, 12,  6},   // SK6812W: 300  900  600  300
};

}  // namespace

const char* ledTypeName(LedType type) {
    switch (type) {
        case LedType::WS2811: return "ws2811";
        case LedType::SK6812W: return "sk6812w";
        default: return "ws2812";
    }
}

bool parseLedType(const char* name, LedType& out) {
    if (name == nullptr) return false;
    for (int i = 0; i < kLedTypeCount; i++) {
        LedType type = (LedType) i;
        if (!strcasecmp(name, ledTypeName(type))) {
            out = type;
            return true;
        }
    }
    return false;
}

WS2812Driver::WS2812Driver(gpio_num_t pin, LedType type, size_t led_count)
    : pin(pin), type(type), led_count(led_count)
{
    init_rmt();
    ESP_LOGI(TAG, "LED driver initialized for %d x %s on GPIO %d", led_count, ledTypeName(type), pin);

    black = {{0x00, 0x00, 0x00, 0x00}};
    state = new color_t[led_count];
    wire_buffer = new uint8_t[led_count * kChips[(int) type].bytesPerLed];

    clear();
}

void WS2812Driver::init_rmt() {
    uint32_t resolution = 20 * 1000 * 1000;   // 50 ns per tick
    const Chip& chip = kChips[(int) type];

    rmt_tx_channel_config_t channel_config = {};
    channel_config.gpio_num = pin;
    channel_config.clk_src = RMT_CLK_SRC_DEFAULT;
    channel_config.resolution_hz = resolution;
    channel_config.mem_block_symbols = 64;
    channel_config.trans_queue_depth = 1;
    // No DMA: the classic ESP32 does not support it and rmt_new_tx_channel()
    // fails with ESP_ERR_NOT_SUPPORTED when with_dma is set.
    ESP_ERROR_CHECK(rmt_new_tx_channel(&channel_config, &channel));

    rmt_bytes_encoder_config_t encoder_config = {};
    encoder_config.bit0.duration0 = chip.t0h;
    encoder_config.bit0.level0 = 1;
    encoder_config.bit0.duration1 = chip.t0l;
    encoder_config.bit0.level1 = 0;
    encoder_config.bit1.duration0 = chip.t1h;
    encoder_config.bit1.level0 = 1;
    encoder_config.bit1.duration1 = chip.t1l;
    encoder_config.bit1.level1 = 0;
    encoder_config.flags.msb_first = 1;
    ESP_ERROR_CHECK(rmt_new_bytes_encoder(&encoder_config, &encoder));

    transmit_config.loop_count = 0;
}

WS2812Driver::~WS2812Driver() {
    ESP_ERROR_CHECK(rmt_del_channel(channel));
    ESP_ERROR_CHECK(rmt_del_encoder(encoder));
    delete[] state;
    delete[] wire_buffer;
}

void WS2812Driver::set_color(size_t led, color_t& color) {
    if (!range_check(led)) {
        ESP_LOGW(TAG, "LED index out of range: %d.", led);
        return;
    }
    state[led] = color;
}

void WS2812Driver::set_all_colors(color_t& color) {
    for (size_t i = 0; i < led_count; i++) {
        state[i] = color;
    }
}

color_t WS2812Driver::get_color(size_t led) {
    if (!range_check(led)) {
        return black;
    }
    return state[led];
}

void WS2812Driver::clear() {
    for (size_t i = 0; i < led_count; i++) {
        state[i] = black;
    }
    update();
}

bool WS2812Driver::range_check(size_t led) {
    return led < led_count;
}

void WS2812Driver::update() {
    const Chip& chip = kChips[(int) type];
    for (size_t i = 0; i < led_count; i++) {
        const color_field_t& c = state[i].brg;
        // white LEDs get the brightness shared by all channels on top
        uint8_t channels[4] = {c.red, c.green, c.blue, (uint8_t) std::min(c.red, std::min(c.green, c.blue))};
        for (int b = 0; b < chip.bytesPerLed; b++) {
            wire_buffer[i * chip.bytesPerLed + b] = channels[chip.order[b]];
        }
    }
    ESP_ERROR_CHECK(rmt_transmit(channel, encoder, wire_buffer, led_count * chip.bytesPerLed, &transmit_config));
    ESP_ERROR_CHECK(rmt_tx_wait_all_done(channel, -1));
}
