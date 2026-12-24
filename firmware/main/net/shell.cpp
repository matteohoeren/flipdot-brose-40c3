#include "shell.h"

#include <ctype.h>
#include <string.h>
#include <time.h>

#include <esp_log.h>
#include <esp_system.h>

#include "../libs/clock.h"

#include "../chain/chain.h"
#include "../drivers/ws2812driver.h"
#include "../layout.h"
#include "../data/schedule.h"
#include "../settings.h"
#include "../version.h"
#include "../libs/wifi.h"
#include "../leds.h"

#define TAG "shell"

namespace fd {
namespace shell {

namespace {

std::vector<std::string> tokenize(const std::string& line) {
    std::vector<std::string> result;
    size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && isspace((unsigned char) line[i])) i++;
        size_t start = i;
        while (i < line.size() && !isspace((unsigned char) line[i])) i++;
        if (i > start) result.push_back(line.substr(start, i - start));
    }
    return result;
}

// Joins `args` from index `from`, so messages keep their spaces.
std::string rest(const std::vector<std::string>& args, size_t from) {
    std::string result;
    for (size_t i = from; i < args.size(); i++) {
        if (i > from) result += ' ';
        result += args[i];
    }
    return result;
}

bool parseInt(const std::string& s, int& out) {
    char* end;
    out = (int) strtol(s.c_str(), &end, 10);
    return !s.empty() && *end == 0;
}

bool argNo(const std::vector<std::string>& args, size_t index, int& out) {
    return args.size() > index && parseInt(args[index], out);
}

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
             FD_VERSION, modeName(st.mode), layout::width(), Frame::kHeight,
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

std::string clockStatus() {
    fd::ClockStatus c = engine.getStatus().clock;
    char buffer[96];
    snprintf(buffer, sizeof(buffer), "clock %s, %d ms per card, turning %s%s\n", c.hours12 ? "12h" : "24h",
             c.delay, c.direction ? "down" : "up", c.synced ? "" : ", time not synchronised");
    return buffer;
}

std::string pongStatus() {
    fd::PongStatus p = engine.getStatus().pong;
    char buffer[160];
    static const char* speed[] = {"slow", "normal", "fast"};
    static const char* paddle[] = {"short", "normal", "long"};
    static const char* cpu[] = {"easy", "normal", "hard"};
    snprintf(buffer, sizeof(buffer),
             "pong %d:%d, left %s, right %s%s\n"
             "ball %s, paddle %s, cpu %s, %s\n",
             p.left.score, p.right.score, p.left.human ? "human" : (p.left.cpu ? "cpu" : "manual"),
             p.right.human ? "human" : (p.right.cpu ? "cpu" : "manual"), p.paused ? ", paused" : "",
             speed[p.speed], paddle[p.paddle], cpu[p.cpu],
             p.score > 0 ? ("first to " + std::to_string(p.score)).c_str() : "endless");
    return buffer;
}

std::string fahrplanStatus() {
    schedule::State state = schedule::state();
    switch (state) {
        case schedule::State::Idle: return "fahrplan: idle, 'fahrplan refresh' to load\n";
        case schedule::State::Busy: return "fahrplan: loading ...\n";
        case schedule::State::Error: return std::string("fahrplan: ") + schedule::error() + "\n";
        case schedule::State::Ok: break;
    }
    schedule::Talk talks[8];
    size_t n = schedule::copyTalks(talks, 8);
    std::string result = "fahrplan: fetched " + std::to_string((long long) (time(nullptr) - schedule::fetchedAt())) +
                         " s ago, next " + std::to_string(n) + " talks\n";
    for (size_t i = 0; i < n; i++) {
        result += std::string(talks[i].now ? "NOW  " : "NEXT ") + (talks[i].start + 11) + " " + talks[i].room +
                  ": " + talks[i].name + "\n";
    }
    return result;
}

}  // namespace

std::string lower(const std::string& s) {
    std::string result = s;
    for (char& c : result) c = (char) tolower((unsigned char) c);
    return result;
}

const char* help() {
    return
        "help | status | whoami | reboot\n"
        "mode ticker|canvas|life|pong|schedule|clock   text <message>\n"
        "draw <x> <y> <0|1>   draw clear|fill|invert|random\n"
        "pen up|down   move <dx> <dy>   cursor <x> <y>\n"
        "life pause|play|clear|random   life rule conway|highlife|daynight|seeds|maze\n"
        "life speed <1-30>   life wrap on|off\n"
        "pong join left|right   pong up|down|stop [left|right]   pong leave   pong reset\n"
        "pong speed slow|normal|fast   paddle short|normal|long   cpu easy|normal|hard\n"
        "pong score <0-99>   pong pause|resume\n"
        "clock 12h|24h   clock delay <10-250 ms>   clock up|down\n"
        "fahrplan [refresh|url <url>|token <token>|lookahead <min>]\n"
        "panels <1-8>                      this board drives n modules\n"
        "chain <boards 1-8> [addr] | chain off   RS485 chain, board 1 is the master (reboot to apply)\n"
        "led <r> <g> <b>   led fade immediate|linear-slow|linear-medium|linear-quick|slide-slow|slide-medium|slide-quick\n"
        "led type ws2812|ws2811|sk6812w   led count <1-300>   (reboot to apply)\n"
        "speed <px/s>   transition ltr|rtl|random|down|up   default <mode>   hostname <name>\n"
        "timezone [POSIX TZ]              time zone of the clock, e.g. CET-1CEST,M3.5.0,M10.5.0/3\n"
        "wifi   wifi ssid <ssid>   wifi pass <password>   wifi on|off\n";
}

std::string execute(const std::string& line, const Session& session) {
    std::vector<std::string> args = tokenize(line);
    if (args.empty()) return "";

    std::string cmd = lower(args[0]);
    Event e{};
    e.session = session;
    int value;

    auto post = [&](Event ev) -> bool { return engine.post(ev); };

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
        if (args.size() == 1) return std::string("mode ") + modeName(engine.getMode()) + "\n";
        ModeId mode;
        if (!parseMode(args[1].c_str(), mode)) return "ERR: unknown mode\n";
        return engine.setMode(mode) ? std::string("mode ") + modeName(mode) + "\n" : "ERR: busy\n";
    } else if (cmd == "text" || cmd == "ticker") {
        if (args.size() < 2) return "ERR: text <message>\n";
        if (!engine.setMode(ModeId::Ticker) || !engine.setText(rest(args, 1).c_str())) return "ERR: busy\n";
        return "ticker set\n";
    } else if (cmd == "draw") {
        if (args.size() == 4 && parseInt(args[1], value)) {
            int y, v;
            if (!parseInt(args[2], y) || !parseInt(args[3], v)) return "ERR: draw <x> <y> <0|1>\n";
            if (!engine.setPixel(value, y, v != 0)) return "ERR: busy\n";
            return "ok\n";
        }
        if (args.size() == 2) {
            std::string action = lower(args[1]);
            int a = action == "clear" ? Event::CanvasClear : action == "fill" ? Event::CanvasFill
                    : action == "invert" ? Event::CanvasInvert : action == "random" ? Event::CanvasRandom : -1;
            if (a < 0) return "ERR: draw clear|fill|invert|random\n";
            e.type = Event::CanvasAction;
            e.a = a;
            return post(e) ? "ok\n" : "ERR: busy\n";
        }
        return "ERR: draw <x> <y> <0|1> | draw clear|fill|invert|random\n";
    } else if (cmd == "pen") {
        if (args.size() != 2) return "ERR: pen up|down\n";
        e.type = Event::Pen;
        e.a = lower(args[1]) == "down" ? 1 : 0;
        return post(e) ? "ok\n" : "ERR: busy\n";
    } else if (cmd == "move") {
        int dy;
        if (!argNo(args, 1, value) || !argNo(args, 2, dy)) return "ERR: move <dx> <dy>\n";
        e.type = Event::Move;
        e.a = value;
        e.b = dy;
        return post(e) ? "ok\n" : "ERR: busy\n";
    } else if (cmd == "cursor") {
        int y;
        if (!argNo(args, 1, value) || !argNo(args, 2, y)) return "ERR: cursor <x> <y>\n";
        e.type = Event::CursorTo;
        e.a = value;
        e.b = y;
        return post(e) ? "ok\n" : "ERR: busy\n";
    } else if (cmd == "life") {
        if (args.size() < 2) return "ERR: life pause|play|clear|random|rule|speed|wrap\n";
        std::string action = lower(args[1]);
        if (action == "pause" || action == "play" || action == "clear" || action == "random") {
            e.type = Event::LifeAction;
            e.a = action == "pause" ? Event::LifePause : action == "play" ? Event::LifePlay
                   : action == "clear" ? Event::LifeClear : Event::LifeRandom;
            return post(e) ? "ok\n" : "ERR: busy\n";
        }
        if (action == "rule") {
            static const char* rules[] = {"conway", "highlife", "daynight", "seeds", "maze"};
            if (args.size() != 3) return "ERR: life rule conway|highlife|daynight|seeds|maze\n";
            std::string rule = lower(args[2]);
            for (int i = 0; i < 5; i++) {
                if (rule == rules[i]) {
                    e.type = Event::LifeRule;
                    e.a = i;
                    if (!post(e)) return "ERR: busy\n";
                    engine.setMode(ModeId::Life);
                    return "rule " + rule + "\n";
                }
            }
            return "ERR: unknown rule\n";
        }
        if (action == "speed") {
            if (!argNo(args, 2, value) || value < 1 || value > 30) return "ERR: life speed <1-30>\n";
            e.type = Event::LifeSpeed;
            e.a = value;
            return post(e) ? "speed " + std::to_string(value) + "\n" : "ERR: busy\n";
        }
        if (action == "wrap") {
            if (args.size() != 3) return "ERR: life wrap on|off\n";
            e.type = Event::LifeWrap;
            e.a = lower(args[2]) == "on" ? 1 : 0;
            return post(e) ? "ok\n" : "ERR: busy\n";
        }
        return "ERR: unknown life command\n";
    } else if (cmd == "clock") {
        if (args.size() < 2) return clockStatus();
        std::string action = lower(args[1]);
        e.type = Event::ClockOption;
        if (action == "12h" || action == "24h") {
            e.a = Event::ClockHours12;
            e.b = action == "12h" ? 1 : 0;
        } else if (action == "delay") {
            if (!argNo(args, 2, value) || value < 10 || value > 250) return "ERR: clock delay <10-250 ms>\n";
            e.a = Event::ClockDelay;
            e.b = value;
        } else if (action == "up" || action == "down") {
            e.a = Event::ClockDirection;
            e.b = action == "down" ? 1 : 0;
        } else {
            return clockStatus();
        }
        if (!post(e)) return "ERR: busy\n";
        engine.setMode(ModeId::Clock);
        return "ok\n";
    } else if (cmd == "pong") {
        if (args.size() < 2) return pongStatus();
        std::string action = lower(args[1]);
        if (action == "join") {
            if (args.size() != 3 || (lower(args[2]) != "left" && lower(args[2]) != "right")) {
                return "ERR: pong join left|right\n";
            }
            int side = lower(args[2]) == "left" ? 0 : 1;
            fd::PongStatus p = engine.getStatus().pong;
            if ((side == 0 ? p.left.human : p.right.human) && session.id != 0) return "ERR: side is taken\n";
            e.type = Event::PongJoin;
            e.a = side;
            if (!post(e)) return "ERR: busy\n";
            engine.setMode(ModeId::Pong);
            return "joined " + lower(args[2]) + " (pong up|down|stop)\n";
        }
        if (action == "leave") {
            e.type = Event::PongLeave;
            e.a = args.size() > 2 ? (lower(args[2]) == "right" ? 1 : 0) : -1;
            if (e.a < 0) {
                for (int side = 0; side < 2; side++) {
                    e.a = side;
                    post(e);
                }
            } else if (!post(e)) {
                return "ERR: busy\n";
            }
            return "left the game\n";
        }
        if (action == "reset") {
            e.type = Event::PongReset;
            return post(e) ? "ok\n" : "ERR: busy\n";
        }
        if (action == "pause" || action == "resume") {
            e.type = Event::PongOption;
            e.a = action == "pause" ? Event::PongPause : Event::PongResume;
            return post(e) ? "ok\n" : "ERR: busy\n";
        }
        if (action == "speed" || action == "paddle" || action == "cpu") {
            // three-way choices, slow/short/easy first
            static const char* names[3][3] = {{"slow", "normal", "fast"}, {"short", "normal", "long"}, {"easy", "normal", "hard"}};
            int option = action == "speed" ? Event::PongSpeed : action == "paddle" ? Event::PongPaddle : Event::PongCpu;
            if (args.size() != 3) return "ERR: pong speed slow|normal|fast, paddle short|normal|long, cpu easy|normal|hard\n";
            for (int v = 0; v < 3; v++) {
                if (lower(args[2]) == names[option][v]) {
                    e.type = Event::PongOption;
                    e.a = option;
                    e.b = v;
                    return post(e) ? std::string(names[option][v]) + "\n" : "ERR: busy\n";
                }
            }
            return "ERR: unknown value\n";
        }
        if (action == "score") {
            if (!argNo(args, 2, value) || value < 0 || value > 99) return "ERR: pong score <0-99, 0 = endless>\n";
            e.type = Event::PongOption;
            e.a = Event::PongScore;
            e.b = value;
            return post(e) ? "ok\n" : "ERR: busy\n";
        }
        int dir = action == "up" ? -1 : action == "down" ? 1 : action == "stop" ? 0 : -2;
        if (dir == -2) return pongStatus();
        // moves the paddle(s) this session joined; with an explicit side it
        // also works for one-shot transports like UDP
        e.type = Event::PongDir;
        e.b = dir;
        if (args.size() > 2) {
            e.a = lower(args[2]) == "right" ? 1 : 0;
            return post(e) ? "ok\n" : "ERR: busy\n";
        }
        fd::PongStatus p = engine.getStatus().pong;
        bool any = false;
        for (int side = 0; side < 2; side++) {
            bool human = side == 0 ? p.left.human : p.right.human;
            if (!human || session.id == 0) {
                e.a = side;
                any = post(e) || any;
            }
        }
        return any ? "ok\n" : "ERR: pong join left|right first\n";
    } else if (cmd == "fahrplan" || cmd == "schedule") {
        if (args.size() == 1) return fahrplanStatus();
        std::string action = lower(args[1]);
        Settings s = settings.get();
        if (action == "refresh") {
            schedule::requestRefresh();
            return "loading ...\n";
        } else if (action == "url") {
            if (args.size() < 3) return "ERR: fahrplan url <url>\n";
            strlcpy(s.schedule_url, rest(args, 2).c_str(), sizeof(s.schedule_url));
        } else if (action == "token") {
            if (args.size() < 3) return "ERR: fahrplan token <token>\n";
            strlcpy(s.schedule_token, args[2].c_str(), sizeof(s.schedule_token));
        } else if (action == "lookahead") {
            if (!argNo(args, 2, value) || value < 5 || value > 240) return "ERR: fahrplan lookahead <5-240 minutes>\n";
            s.schedule_lookahead = (uint8_t) value;
        } else {
            return "ERR: fahrplan refresh|url|token|lookahead\n";
        }
        settings.set(s);
        return "saved\n";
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
        ModeId mode;
        if (args.size() != 2 || !parseMode(args[1].c_str(), mode)) return "ERR: default ticker|canvas|life|pong|schedule|clock\n";
        Settings s = settings.get();
        strlcpy(s.default_mode, modeName(mode), sizeof(s.default_mode));
        settings.set(s);
        return "default mode " + std::string(modeName(mode)) + "\n";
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

    return "ERR: unknown command, try 'help'\n";
}

}  // namespace shell
}  // namespace fd
