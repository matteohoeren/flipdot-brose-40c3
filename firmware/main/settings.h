#pragma once

#include <stdint.h>
#include <stddef.h>

namespace fd {

enum class ModeId : uint8_t { Ticker = 0, Canvas, Life, Pong, Schedule, Clock };
constexpr int kModeCount = 6;

// Mode ids by name, `ticker`, `canvas`, `life`, `pong`, `schedule`.
bool parseMode(const char* name, ModeId& out);
const char* modeName(ModeId mode);

// Everything the user can configure, stored as one NVS blob.  Defaults are
// applied field by field when a stored value is missing or implausible.
struct Settings {
    uint16_t version = 1;

    char hostname[32] = "flipdot-km";
    char default_mode[12] = "life";
    uint16_t flip_speed = 2000;       // pixels per second, 100..5000
    char transition[8] = "ltr";       // ltr | rtl | random | down | up
    uint16_t idle_timeout = 300;      // seconds, 0 = never

    char topology[8] = "module";      // module (one board, 1..8 panels) | rs485 (chain of boards)
    uint8_t panels = 4;               // module topology: Brose modules on this board
    uint8_t chain_addr = 1;           // rs485 topology: position of this board, 1 = leftmost = master
    uint8_t chain_count = 1;          // rs485 topology: number of boards in the chain

    char schedule_url[128] = "https://api.events.ccc.de/congress/2026";
    char schedule_token[96] = "";     // "Authorization: Bearer <token>"
    uint8_t schedule_lookahead = 45;  // minutes

    char led_type[10] = "ws2812";     // ws2812 | ws2811 | sk6812w (applies after reboot)
    uint16_t led_count = 36;          // 1..300 (applies after reboot)

    // POSIX TZ string for the clock, default Central European Time
    char timezone[48] = "CET-1CEST,M3.5.0,M10.5.0/3";

    // Runtime only (not persisted): ticker text
};

class SettingsStore {
public:
    void load();

    // Copy of the current settings.  Cheap, take one and work with it.
    Settings get();

    // Applies `s`, validates ranges and persists.  Returns false if NVS
    // could not be written; the values are applied anyway.
    bool set(const Settings& s);

    // The message shown by the ticker mode.  Not persisted.
    void setTickerText(const char* text);
    void getTickerText(char* out, size_t len);

    // Helper: clamps every field into its valid range.
    static void validate(Settings& s);

private:
    Settings current;
    char ticker[161] = "";
    void* mutex = nullptr;   // FreeRTOS mutex, guards `current` and `ticker`
};

extern SettingsStore settings;

}  // namespace fd
