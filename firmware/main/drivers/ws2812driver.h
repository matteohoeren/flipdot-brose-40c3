#ifndef WS2812DRIVER_H
#define WS2812DRIVER_H

#include <driver/rmt_tx.h>
#include <stdint.h>

typedef struct {
    uint8_t blue;
    uint8_t red;
    uint8_t green;
    uint8_t padding;
} color_field_t;

union color_t {
    color_field_t brg;
    uint32_t bits;
};

// Addressable LED chips.  They differ in data rate, in the order of the
// colour bytes on the wire and in the number of channels.
enum class LedType : uint8_t {
    WS2812 = 0,   // WS2812/WS2812B and SK6812 RGB: 800 kHz, G R B
    WS2811,       // 400 kHz, R G B
    SK6812W,      // SK6812 RGBW: 800 kHz, G R B W
};
constexpr int kLedTypeCount = 3;

// LED strip driven by the RMT peripheral.  The type and the number of LEDs
// are settings (they need a reboot, see settings.h).
class WS2812Driver {

public:
    WS2812Driver(gpio_num_t pin, LedType type, size_t led_count);
    ~WS2812Driver();

    void set_color(size_t led, color_t& color);
    void set_all_colors(color_t& color);
    void clear();

    color_t get_color(size_t led);
    inline size_t get_led_count() { return led_count; };
    inline LedType get_type() { return type; }

    void update();
    color_t* get_state() { return state; }

private:
    gpio_num_t pin;
    LedType type;
    size_t led_count;

    color_t black;
    color_t* state;

    rmt_channel_handle_t channel = nullptr;
    rmt_encoder_handle_t encoder = nullptr;
    rmt_transmit_config_t transmit_config = {};
    uint8_t* wire_buffer;   // colour bytes in the order the chip expects

    void init_rmt();
    bool range_check(size_t led);
};

const char* ledTypeName(LedType type);   // "ws2812", "ws2811", "sk6812w"
bool parseLedType(const char* name, LedType& out);

#endif //WS2812DRIVER_H
