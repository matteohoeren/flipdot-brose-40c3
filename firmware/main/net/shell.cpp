#include "shell.h"

#include <string.h>
#include <time.h>

#include <esp_log.h>
#include <esp_system.h>

#include "../engine/engine.h"
#include "../libs/clock.h"

#include "../chain/chain.h"
#include "../drivers/ws2812driver.h"
#include "../layout.h"
#include "../settings.h"
#include "../version.h"
#include "../libs/wifi.h"
#include "../leds.h"

#define TAG "shell"

namespace fd {
namespace shell {

namespace {

std::string displayStatus();

std::string status() {
    Settings s = settings.get();
    fd::Status st = engine.getStatus();
    char buffer[512];
    snprintf(buffer, sizeof(buffer),
             "flipdot-brose %s, mode %s, %d x %d px\n"
             "uptime %lld s, free heap %u, %.1f fps\n"
             "wifi %s %s, ip %s\n"
             "flip speed %u px/s, transition %s, default mode %s, idle timeout %u s\n"
             "display %s\n"
             "leds %u x %s\n",
             FD_VERSION, modes::name(st.mode), layout::width(), Frame::kHeight,
             (long long) (time(nullptr) - clock::bootWallClock()), (unsigned) esp_get_free_heap_size(), st.fps,
             Wifi::is_ap() ? "ap" : "station", Wifi::is_connected() ? "connected" : "down",
             Wifi::get_ip().c_str(), s.flip_speed, s.transition, s.default_mode, s.idle_timeout,
             displayStatus().c_str(), s.led_count, s.led_type);
    return buffer;
}

// One line about the display as it is running, e.g.
// "module chain, 4 panel(s), 112 px" or "rs485 chain, board 2 of 3, 84 px".
std::string displayStatus() {
    std::string result;
    if (layout::rs485_) {
        result = "rs485 chain, board " + std::to_string(layout::address()) + " of " +
                 std::to_string(layout::boards()) + (layout::master() ? " (master)" : " (slave)");
    } else {
        result = "module chain, " + std::to_string(layout::panelsPerBoard()) + " panel(s)";
    }
    result += ", " + std::to_string(layout::width()) + " px";
    if (layout::rebootNeeded(settings.get())) result += ", saved settings need a reboot";
    return result;
}

std::string chainStatus() {
    std::string result = displayStatus() + "\n";
    for (int i = 1; i <= layout::boards(); i++) {
        result += "board " + std::to_string(i) + (i == layout::address() ? " (this board)" : "");
        if (i != layout::address()) result += Engine::chainOnline(i) ? " online\n" : " offline\n";
        else result += "\n";
    }
    return result;
}

// The names of the built modes, `a|b|c`, in the order the interfaces list them.
std::string modeNames() {
    std::string result;
    for (int i = 0; i < kModeCount; i++) {
        if (!result.empty()) result += '|';
        result += modes::name(modes::ordered()[i]);
    }
    return result;
}

}  // namespace

const char* help() {
    // the general commands, then what every mode adds; built once, the set of
    // modes does not change while the firmware runs
    static std::string text = std::string("help | status | whoami | reboot\n") +
                              "mode " + modeNames() + "\n";
    for (int i = 0; i < kModeCount; i++) {
        const Mode* mode = engine.mode(modes::ordered()[i]);
        const char* lines = mode ? mode->help() : nullptr;
        if (lines && lines[0]) text += std::string(lines) + "\n";
    }
    text +=
        "panels <1-8>                      this board drives n modules\n"
        "chain <boards 1-8> [addr] | chain off   RS485 chain, board 1 is the master (reboot to apply)\n"
        "led <r> <g> <b>   led fade immediate|linear-slow|linear-medium|linear-quick|slide-slow|slide-medium|slide-quick\n"
        "led type ws2812|ws2811|sk6812w   led count <1-300>   (reboot to apply)\n"
        "speed <px/s>   transition ltr|rtl|random|down|up   default <mode>   hostname <name>\n"
        "timezone [POSIX TZ]              time zone of the clock, e.g. CET-1CEST,M3.5.0,M10.5.0/3\n"
        "wifi   wifi ssid <ssid>   wifi pass <password>   wifi on|off\n";
    return text.c_str();
}

std::string execute(const std::string& line, const Session& session) {
    std::vector<std::string> args = tokenize(line);
    if (args.empty()) return "";

    std::string cmd = lower(args[0]);
    int value;

    if (cmd == "help" || cmd == "?") {
        return help();
    } else if (cmd == "status") {
        return status();
    } else if (cmd == "whoami") {
        return "flipdot-brose " FD_VERSION "\n";
    } else if (cmd == "reboot") {
        // give the reply a moment to leave the device
        vTaskDelay(pdMS_TO_TICKS(100));
        esp_restart();
    } else if (cmd == "mode") {
        if (args.size() == 1) return std::string("mode ") + modes::name(engine.getMode()) + "\n";
        ModeId mode = modes::find(args[1].c_str());
        if (mode == kNoMode) return "ERR: unknown mode\n";
        return engine.setMode(mode) ? std::string("mode ") + modes::name(mode) + "\n" : "ERR: busy\n";
    } else if (cmd == "panels") {
        // one board, `n` Brose modules on its panel bus
        Settings s = settings.get();
        if (args.size() == 1) return "panels " + std::to_string(s.panels) + "\n";
        if (!argNo(args, 1, value) || value < 1 || value > 8) return "ERR: panels <1-8>\n";
        strlcpy(s.topology, "module", sizeof(s.topology));
        s.panels = (uint8_t) value;
        s.chain_count = 1;
        s.chain_addr = 1;
        settings.set(s);
        return "saved, reboot to apply\n";
    } else if (cmd == "chain") {
        if (args.size() == 1 || lower(args[1]) == "status") return chainStatus();
        Settings s = settings.get();
        if (lower(args[1]) == "off") {
            strlcpy(s.topology, "module", sizeof(s.topology));
            s.chain_count = 1;
            s.chain_addr = 1;
        } else {
            // RS485 chain: <boards> [address], board 1 is the master
            if (!argNo(args, 1, value) || value < 1 || value > 8) return "ERR: chain <boards 1-8> [address]\n";
            int addr = 1;
            if (args.size() > 2 && !parseInt(args[2], addr)) return "ERR: chain <boards 1-8> [address]\n";
            strlcpy(s.topology, "rs485", sizeof(s.topology));
            s.chain_count = (uint8_t) value;
            s.chain_addr = (uint8_t) addr;
        }
        settings.set(s);
        return "saved, reboot to apply\n";
    } else if (cmd == "led") {
        if (args.size() == 3 && (lower(args[1]) == "type" || lower(args[1]) == "count")) {
            Settings s = settings.get();
            LedType type;
            if (lower(args[1]) == "type") {
                if (!parseLedType(args[2].c_str(), type)) return "ERR: led type ws2812|ws2811|sk6812w\n";
                strlcpy(s.led_type, ledTypeName(type), sizeof(s.led_type));
            } else {
                if (!parseInt(args[2], value) || value < 1 || value > 300) return "ERR: led count <1-300>\n";
                s.led_count = (uint16_t) value;
            }
            settings.set(s);
            return "saved, reboot to apply\n";
        }
        if (args.size() >= 3 && lower(args[1]) == "fade") {
            int mode = leds::parseFade(args[2].c_str());
            if (mode < 0) return "ERR: led fade immediate|linear-slow|...|slide-quick\n";
            leds::setFade(mode);
            return "fade set\n";
        }
        int r, g, b;
        if (!argNo(args, 1, r) || !argNo(args, 2, g) || !argNo(args, 3, b) ||
            r < 0 || r > 255 || g < 0 || g > 255 || b < 0 || b > 255) {
            return "ERR: led <r> <g> <b>\n";
        }
        leds::setColor(r, g, b);
        return "ok\n";
    } else if (cmd == "speed") {
        if (!argNo(args, 1, value) || value < 100 || value > 5000) return "ERR: speed <100-5000>\n";
        engine.setFlipSpeed((uint16_t) value);
        Settings s = settings.get();
        s.flip_speed = (uint16_t) value;
        settings.set(s);
        return "speed " + std::to_string(value) + "\n";
    } else if (cmd == "transition") {
        std::string name = args.size() > 1 ? lower(args[1]) : "";
        if (name != "ltr" && name != "rtl" && name != "random" && name != "down" && name != "up") {
            return "ERR: transition ltr|rtl|random|down|up\n";
        }
        engine.setTransition(name.c_str());
        Settings s = settings.get();
        strlcpy(s.transition, name.c_str(), sizeof(s.transition));
        settings.set(s);
        return "transition " + name + "\n";
    } else if (cmd == "default") {
        ModeId mode = args.size() == 2 ? modes::find(args[1].c_str()) : kNoMode;
        if (mode == kNoMode) return "ERR: default " + modeNames() + "\n";
        Settings s = settings.get();
        strlcpy(s.default_mode, modes::name(mode), sizeof(s.default_mode));
        settings.set(s);
        return "default mode " + std::string(modes::name(mode)) + "\n";
    } else if (cmd == "timezone") {
        if (args.size() == 1) return "timezone " + std::string(settings.get().timezone) + "\n";
        if (args.size() != 2 || args[1].size() >= sizeof(Settings::timezone) - 1) {
            return "ERR: timezone <POSIX TZ, e.g. CET-1CEST,M3.5.0,M10.5.0/3>\n";
        }
        Settings s = settings.get();
        strlcpy(s.timezone, args[1].c_str(), sizeof(s.timezone));
        if (!settings.set(s)) return "ERR: not saved\n";
        clock::applyTimezone(settings.get().timezone);
        return "timezone " + std::string(settings.get().timezone) + "\n";
    } else if (cmd == "hostname") {
        if (args.size() != 2 || args[1].size() > 31) return "ERR: hostname <name>\n";
        Settings s = settings.get();
        strlcpy(s.hostname, args[1].c_str(), sizeof(s.hostname));
        settings.set(s);
        return "saved, reboot to apply\n";
    } else if (cmd == "wifi") {
        if (args.size() == 1 || lower(args[1]) == "status") {
            return "wifi " + std::string(Wifi::is_ap() ? "access point" : Wifi::is_connected() ? "connected" : "station")
                   + ", ssid '" + Wifi::get_ssid() + "', ip " + Wifi::get_ip() + "\n";
        }
        std::string action = lower(args[1]);
        if (action == "ssid" && args.size() == 3) return Wifi::set_ssid(args[2]) ? "saved\n" : "ERR: not saved\n";
        if (action == "pass" && args.size() == 3) return Wifi::set_pass(args[2]) ? "saved\n" : "ERR: 8..63 characters\n";
        if (action == "on") return Wifi::reconnect(), "connecting ...\n";
        if (action == "off") return Wifi::disable() ? "wifi off\n" : "ERR: wifi off failed\n";
        return "ERR: wifi ssid <ssid> | wifi pass <password> | wifi on | wifi off\n";
    }

    // everything else belongs to a mode: the first word is one of its commands
    args[0] = cmd;
    if (const Mode* mode = engine.modeForTextCommand(cmd.c_str())) return mode->command(args, session);

    return "ERR: unknown command, try 'help'\n";
}

}  // namespace shell
}  // namespace fd
