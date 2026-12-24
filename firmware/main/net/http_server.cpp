#include "http_server.h"

#include <string.h>
#include <time.h>

#include <cJSON.h>
#include <esp_http_server.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <esp_system.h>

#include "../layout.h"
#include "../drivers/ws2812driver.h"
#include "../buffers/ws2812buffer.h"
#include "../data/schedule.h"
#include "../libs/clock.h"
#include "../engine/engine.h"
#include "../libs/clock.h"
#include "../libs/wifi.h"
#include "../leds.h"
#include "../settings.h"
#include "../version.h"
#include "shell.h"

#define TAG "http"

// The web UI as a single gzipped HTML document, generated at build time.
extern const uint8_t webui_html_gz[];
extern const unsigned webui_html_gz_len;


// the LED strip, owned by main.cpp
extern WS2812Driver* ledDriver;
extern WS2812Buffer* ledBuffer;

namespace fd::http {

namespace {

httpd_handle_t server = nullptr;
constexpr int kMaxFd = 31;               // socket fds are small integers
bool wsClient[kMaxFd + 1] = {};         // indexed by socket fd, true for websocket clients
int clientCount = 0;

// Frames travel engine task -> httpd task.  The engine only ever writes the
// newest frame and never blocks; the httpd task sends it and repeats if a
// newer one arrived meanwhile, so the last frame of a burst is never lost.
uint8_t* frameLatest = nullptr;        // written by the engine task
uint8_t* frameSending = nullptr;       // being sent by the httpd task
bool frameQueued = false;              // sendFrameWork is queued or running
uint32_t frameSeq = 0;                 // bumped for every new frame
uint32_t frameSent = 0;
portMUX_TYPE frameMux = portMUX_INITIALIZER_UNLOCKED;

// ---- helpers ----

int sessionId(httpd_req_t* req) {
    return 1000 + httpd_req_to_sockfd(req);
}

// Sends one frame; a client that does not take it (send timeout) is closed
// so it cannot stall the others.
void sendWs(int fd, httpd_ws_type_t type, const uint8_t* data, size_t len) {
    httpd_ws_frame_t packet = {};
    packet.type = type;
    packet.payload = (uint8_t*) data;
    packet.len = len;
    if (httpd_ws_send_frame_async(server, fd, &packet) != ESP_OK) {
        wsClient[fd] = false;
        clientCount--;
        ESP_LOGW(TAG, "websocket client %d is not reading, closing it", fd);
        httpd_sess_trigger_close(server, fd);
    }
}

void sendWsText(int fd, const char* text) {
    sendWs(fd, HTTPD_WS_TYPE_TEXT, (const uint8_t*) text, strlen(text));
}

void sendWsFrameTo(int fd, const uint8_t* data, size_t len) {
    sendWs(fd, HTTPD_WS_TYPE_BINARY, data, len);
}

// Adds the boards ("nodes") of the virtual display to `json`.  A slave only
// knows about itself, the master reports the whole chain.
void addNodes(cJSON* json) {
    cJSON* nodes = cJSON_AddArrayToObject(json, "nodes");
    int shown = layout::master() ? layout::boards() : 1;
    for (int i = 0; i < shown; i++) {
        cJSON* node = cJSON_CreateObject();
        int addr = layout::master() ? i + 1 : layout::address();
        cJSON_AddNumberToObject(node, "addr", addr);
        cJSON_AddBoolToObject(node, "online", Engine::chainOnline(addr));
        cJSON_AddItemToArray(nodes, node);
    }
}

void sendJson(httpd_req_t* req, cJSON* json, int status = 200) {
    char* text = cJSON_PrintUnformatted(json);
    cJSON_Delete(json);
    httpd_resp_set_status(req, status == 200 ? "200 OK" : "400 Bad Request");
    httpd_resp_set_type(req, HTTPD_TYPE_JSON);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_sendstr(req, text);
    cJSON_free(text);
}

void sendError(httpd_req_t* req, const char* message) {
    cJSON* json = cJSON_CreateObject();
    cJSON_AddStringToObject(json, "error", message);
    sendJson(req, json, 400);
}

bool readBody(httpd_req_t* req, std::string& body) {
    size_t total = req->content_len;
    if (total > 8192) return false;
    char buffer[1024];
    while (total > 0) {
        int ret = httpd_req_recv(req, buffer, total < sizeof(buffer) ? total : sizeof(buffer));
        if (ret <= 0) return false;   // connection lost
        body.append(buffer, (size_t) ret);
        total -= (size_t) ret;
    }
    return true;
}

cJSON* parseBody(httpd_req_t* req) {
    std::string body;
    if (!readBody(req, body)) return nullptr;
    cJSON* json = cJSON_ParseWithLength(body.c_str(), body.size());
    if (json == nullptr) ESP_LOGW(TAG, "bad json");
    return json;
}

void addStatus(cJSON* json) {
    Settings s = settings.get();
    fd::Status st = engine.getStatus();

    cJSON_AddStringToObject(json, "version", FD_VERSION);
    cJSON_AddNumberToObject(json, "uptime", (double) (time(nullptr) - clock::bootWallClock()));
    cJSON_AddStringToObject(json, "mode", modeName(st.mode));
    cJSON_AddStringToObject(json, "hostname", s.hostname);
    cJSON_AddStringToObject(json, "ip", Wifi::get_ip().c_str());
    cJSON_AddNumberToObject(json, "free_heap", esp_get_free_heap_size());
    cJSON_AddNumberToObject(json, "fps", st.fps);

    cJSON* wifi = cJSON_AddObjectToObject(json, "wifi");
    cJSON_AddStringToObject(wifi, "ssid", Wifi::get_ssid().c_str());
    cJSON_AddBoolToObject(wifi, "enabled", Wifi::is_enabled());
    cJSON_AddBoolToObject(wifi, "connected", Wifi::is_connected());
    cJSON_AddNumberToObject(wifi, "rssi", Wifi::rssi());
    cJSON_AddBoolToObject(wifi, "ap", Wifi::is_ap());

    addNodes(json);
    cJSON_AddNumberToObject(json, "clients", clientCount);
    cJSON_AddBoolToObject(json, "time_synced", clock::synced());

    // the display as it is running right now (the settings may differ until
    // the next reboot)
    cJSON* display = cJSON_AddObjectToObject(json, "display");
    cJSON_AddStringToObject(display, "topology", layout::isRs485(s) ? "rs485" : "module");
    cJSON_AddNumberToObject(display, "panels", layout::panelsPerBoard());
    cJSON_AddNumberToObject(display, "boards", layout::boards());
    cJSON_AddNumberToObject(display, "board", layout::address());
    cJSON_AddNumberToObject(display, "width", layout::width());
    cJSON_AddNumberToObject(display, "height", Frame::kHeight);
    cJSON_AddNumberToObject(display, "panel_w", layout::kModuleWidth);
    cJSON_AddStringToObject(display, "transition", engine.getTransition());
    cJSON_AddNumberToObject(display, "flip_speed", engine.getFlipSpeed());

    int r, g, b;
    leds::getColor(r, g, b);
    cJSON* led = cJSON_AddObjectToObject(json, "led");
    cJSON_AddNumberToObject(led, "r", r);
    cJSON_AddNumberToObject(led, "g", g);
    cJSON_AddNumberToObject(led, "b", b);
    cJSON_AddStringToObject(led, "fade", leds::fadeName(leds::getFade()));
    cJSON_AddNumberToObject(led, "count", ledBuffer ? ledBuffer->getLedCount() : 0);
    cJSON_AddStringToObject(led, "type", ledTypeName(ledDriver ? ledDriver->get_type() : LedType::WS2812));
}

const char* lifeRuleName(int rule) {
    static const char* rules[] = {"conway", "highlife", "daynight", "seeds", "maze"};
    return rule >= 0 && rule < 5 ? rules[rule] : "?";
}

cJSON* stateJson() {
    cJSON* json = cJSON_CreateObject();
    fd::Status st = engine.getStatus();
    cJSON_AddStringToObject(json, "t", "state");
    cJSON_AddStringToObject(json, "mode", modeName(st.mode));
    cJSON_AddNumberToObject(json, "gen", st.life.generation);
    cJSON_AddNumberToObject(json, "pop", st.life.population);
    cJSON_AddNumberToObject(json, "fps", st.fps);

    if (st.mode == ModeId::Life) {
        cJSON* life = cJSON_AddObjectToObject(json, "life");
        cJSON_AddBoolToObject(life, "running", st.life.running);
        cJSON_AddStringToObject(life, "rule", lifeRuleName(st.life.rule));
        cJSON_AddNumberToObject(life, "speed", st.life.speed);
        cJSON_AddBoolToObject(life, "wrap", st.life.wrap);
    } else {
        cJSON_AddNullToObject(json, "life");
    }

    if (st.mode == ModeId::Pong) {
        cJSON* pong = cJSON_AddObjectToObject(json, "pong");
        cJSON* ball = cJSON_AddArrayToObject(pong, "ball");
        cJSON_AddItemToArray(ball, cJSON_CreateNumber(st.pong.ballX));
        cJSON_AddItemToArray(ball, cJSON_CreateNumber(st.pong.ballY));
        for (int side = 0; side < 2; side++) {
            const fd::PongSide& s = side == 0 ? st.pong.left : st.pong.right;
            cJSON* obj = cJSON_AddObjectToObject(pong, side == 0 ? "left" : "right");
            cJSON_AddNumberToObject(obj, "y", s.y);
            cJSON_AddNumberToObject(obj, "score", s.score);
            cJSON_AddNumberToObject(obj, "dir", s.dir);
            if (s.human) cJSON_AddStringToObject(obj, "player", "web");
            else if (s.cpu) cJSON_AddStringToObject(obj, "player", "cpu");
            else cJSON_AddNullToObject(obj, "player");
            cJSON_AddBoolToObject(obj, "joined", s.human);
        }
        cJSON_AddBoolToObject(pong, "serving", st.pong.serving);
        static const char* speeds[] = {"slow", "normal", "fast"};
        static const char* paddles[] = {"short", "normal", "long"};
        static const char* cpus[] = {"easy", "normal", "hard"};
        cJSON* options = cJSON_AddObjectToObject(pong, "options");
        cJSON_AddStringToObject(options, "speed", speeds[st.pong.speed]);
        cJSON_AddStringToObject(options, "paddle", paddles[st.pong.paddle]);
        cJSON_AddNumberToObject(options, "score", st.pong.score);
        cJSON_AddStringToObject(options, "cpu", cpus[st.pong.cpu]);
        cJSON_AddBoolToObject(options, "paused", st.pong.paused);
    } else {
        cJSON_AddNullToObject(json, "pong");
    }

    if (st.mode == ModeId::Clock) {
        cJSON* clock = cJSON_AddObjectToObject(json, "clock");
        cJSON_AddBoolToObject(clock, "hours12", st.clock.hours12);
        cJSON_AddNumberToObject(clock, "delay", st.clock.delay);
        cJSON_AddStringToObject(clock, "direction", st.clock.direction ? "down" : "up");
        cJSON_AddBoolToObject(clock, "synced", st.clock.synced);
    } else {
        cJSON_AddNullToObject(json, "clock");
    }

    addNodes(json);
    cJSON_AddNumberToObject(json, "clients", clientCount);
    return json;
}

// ---- REST ----

esp_err_t indexHandler(httpd_req_t* req) {
    httpd_resp_set_status(req, "200 OK");
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    return httpd_resp_send(req, (const char*) webui_html_gz, webui_html_gz_len);
}

esp_err_t statusHandler(httpd_req_t* req) {
    cJSON* json = cJSON_CreateObject();
    addStatus(json);
    sendJson(req, json);
    return ESP_OK;
}

// The LED strip is set up at boot, so another count or type needs a reboot.
bool ledSetupDiffers(const Settings& s) {
    LedType type;
    bool parsed = parseLedType(s.led_type, type);
    return !parsed || !ledDriver || type != ledDriver->get_type() || s.led_count != ledDriver->get_led_count();
}

void settingsToJson(cJSON* json, bool secrets) {
    Settings s = settings.get();
    cJSON_AddStringToObject(json, "hostname", s.hostname);
    cJSON_AddStringToObject(json, "default_mode", s.default_mode);
    cJSON_AddNumberToObject(json, "flip_speed", s.flip_speed);
    cJSON_AddStringToObject(json, "transition", s.transition);
    cJSON_AddNumberToObject(json, "idle_timeout", s.idle_timeout);
    cJSON_AddStringToObject(json, "topology", layout::isRs485(s) ? "rs485" : "module");
    cJSON_AddNumberToObject(json, "panels", s.panels);
    cJSON* chain = cJSON_AddObjectToObject(json, "chain");
    cJSON_AddNumberToObject(chain, "addr", s.chain_addr);
    cJSON_AddNumberToObject(chain, "count", s.chain_count);
    cJSON* schedule = cJSON_AddObjectToObject(json, "schedule");
    cJSON_AddStringToObject(schedule, "url", secrets ? s.schedule_url : "");
    cJSON_AddStringToObject(schedule, "token", secrets ? s.schedule_token : "");
    cJSON_AddNumberToObject(schedule, "lookahead", s.schedule_lookahead);
    cJSON_AddStringToObject(json, "led_type", s.led_type);
    cJSON_AddNumberToObject(json, "led_count", s.led_count);
    cJSON_AddStringToObject(json, "timezone", s.timezone);
    cJSON_AddBoolToObject(json, "secrets", secrets);
    cJSON_AddBoolToObject(json, "reboot_needed", layout::rebootNeeded(s) || ledSetupDiffers(s));
}

esp_err_t getSettingsHandler(httpd_req_t* req) {
    char query[32];
    bool secrets = httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK &&
                   strstr(query, "secrets=1") != nullptr;
    cJSON* json = cJSON_CreateObject();
    settingsToJson(json, secrets);
    sendJson(req, json);
    return ESP_OK;
}

void copyJsonString(cJSON* json, const char* key, char* dst, size_t len) {
    cJSON* item = cJSON_GetObjectItemCaseSensitive(json, key);
    if (cJSON_IsString(item) && item->valuestring) strlcpy(dst, item->valuestring, len);
}

esp_err_t putSettingsHandler(httpd_req_t* req) {
    cJSON* json = parseBody(req);
    if (json == nullptr) {
        sendError(req, "invalid JSON");
        return ESP_OK;
    }
    Settings s = settings.get();
    copyJsonString(json, "hostname", s.hostname, sizeof(s.hostname));
    copyJsonString(json, "default_mode", s.default_mode, sizeof(s.default_mode));
    copyJsonString(json, "transition", s.transition, sizeof(s.transition));
    cJSON* item;
    if ((item = cJSON_GetObjectItemCaseSensitive(json, "flip_speed")) && cJSON_IsNumber(item)) {
        s.flip_speed = (uint16_t) item->valueint;
    }
    if ((item = cJSON_GetObjectItemCaseSensitive(json, "idle_timeout")) && cJSON_IsNumber(item)) {
        s.idle_timeout = (uint16_t) item->valueint;
    }
    copyJsonString(json, "topology", s.topology, sizeof(s.topology));
    if ((item = cJSON_GetObjectItemCaseSensitive(json, "panels")) && cJSON_IsNumber(item)) {
        s.panels = (uint8_t) item->valueint;
    }
    cJSON* chain = cJSON_GetObjectItemCaseSensitive(json, "chain");
    if (cJSON_IsObject(chain)) {
        if ((item = cJSON_GetObjectItemCaseSensitive(chain, "addr")) && cJSON_IsNumber(item)) {
            s.chain_addr = (uint8_t) item->valueint;
        }
        if ((item = cJSON_GetObjectItemCaseSensitive(chain, "count")) && cJSON_IsNumber(item)) {
            s.chain_count = (uint8_t) item->valueint;
        }
    }
    LedType ledType;
    if (cJSON_IsString(cJSON_GetObjectItemCaseSensitive(json, "led_type")) &&
        parseLedType(cJSON_GetObjectItemCaseSensitive(json, "led_type")->valuestring, ledType)) {
        strlcpy(s.led_type, ledTypeName(ledType), sizeof(s.led_type));
    }
    if ((item = cJSON_GetObjectItemCaseSensitive(json, "led_count")) && cJSON_IsNumber(item)) {
        s.led_count = (uint16_t) item->valueint;
    }
    if (cJSON_IsString(cJSON_GetObjectItemCaseSensitive(json, "timezone"))) {
        copyJsonString(json, "timezone", s.timezone, sizeof(s.timezone));
    }
    cJSON* schedule = cJSON_GetObjectItemCaseSensitive(json, "schedule");
    if (cJSON_IsObject(schedule)) {
        // url and token are only changed when the field is present: the UI
        // leaves the token out when nobody touched it
        if (cJSON_GetObjectItemCaseSensitive(schedule, "url")) {
            copyJsonString(schedule, "url", s.schedule_url, sizeof(s.schedule_url));
        }
        if (cJSON_GetObjectItemCaseSensitive(schedule, "token")) {
            copyJsonString(schedule, "token", s.schedule_token, sizeof(s.schedule_token));
        }
        if ((item = cJSON_GetObjectItemCaseSensitive(schedule, "lookahead")) && cJSON_IsNumber(item)) {
            s.schedule_lookahead = (uint8_t) item->valueint;
        }
    }
    cJSON_Delete(json);

    bool ok = settings.set(s);
    Settings applied = settings.get();
    engine.setFlipSpeed(applied.flip_speed);
    engine.setTransition(applied.transition);
    clock::applyTimezone(applied.timezone);
    if (layout::rebootNeeded(applied) || ledSetupDiffers(applied)) {
        ESP_LOGI(TAG, "display setup, hostname and LED setup apply after a reboot");
    }

    cJSON* reply = cJSON_CreateObject();
    settingsToJson(reply, false);
    cJSON_AddBoolToObject(reply, "saved", ok);
    sendJson(req, reply);
    return ESP_OK;
}

esp_err_t postModeHandler(httpd_req_t* req) {
    cJSON* json = parseBody(req);
    if (json == nullptr) {
        sendError(req, "invalid JSON");
        return ESP_OK;
    }
    cJSON* mode = cJSON_GetObjectItemCaseSensitive(json, "mode");
    ModeId id;
    if (!cJSON_IsString(mode) || !parseMode(mode->valuestring, id)) {
        cJSON_Delete(json);
        sendError(req, "unknown mode");
        return ESP_OK;
    }
    cJSON_Delete(json);
    if (!engine.setMode(id)) {
        sendError(req, "busy");
        return ESP_OK;
    }
    cJSON* reply = cJSON_CreateObject();
    cJSON_AddStringToObject(reply, "mode", modeName(id));
    sendJson(req, reply);
    return ESP_OK;
}

esp_err_t postCmdHandler(httpd_req_t* req) {
    cJSON* json = parseBody(req);
    if (json == nullptr) {
        sendError(req, "invalid JSON");
        return ESP_OK;
    }
    cJSON* line = cJSON_GetObjectItemCaseSensitive(json, "line");
    if (!cJSON_IsString(line)) {
        cJSON_Delete(json);
        sendError(req, "missing line");
        return ESP_OK;
    }
    Session session;
    session.id = sessionId(req);
    session.transport = Transport::Web;
    std::string reply = shell::execute(line->valuestring, session);
    cJSON_Delete(json);
    cJSON* out = cJSON_CreateObject();
    cJSON_AddStringToObject(out, "text", reply.c_str());
    sendJson(req, out);
    return ESP_OK;
}

esp_err_t getFrameHandler(httpd_req_t* req) {
    std::vector<uint8_t> frame;
    engine.getFrame(frame);
    httpd_resp_set_type(req, HTTPD_TYPE_OCTET);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, (const char*) frame.data(), frame.size());
}

esp_err_t putCanvasFrameHandler(httpd_req_t* req) {
    size_t width = (size_t) engine.getWidth();
    if (req->content_len != width * Frame::kHeight / 8) {
        sendError(req, "frame must be width * 16 / 8 bytes");
        return ESP_OK;
    }
    auto* bits = new BitArray((int) (width * Frame::kHeight));
    uint8_t buffer[layout::kMaxFrameBytes];
    size_t total = req->content_len;
    size_t offset = 0;
    while (total > 0) {
        int ret = httpd_req_recv(req, (char*) buffer + offset, total);
        if (ret <= 0) {
            delete bits;
            return ESP_FAIL;
        }
        total -= (size_t) ret;
        offset += (size_t) ret;
    }
    bits->copy_from(buffer, offset);
    if (!engine.legacyShowFrame(bits)) {
        delete bits;
        sendError(req, "busy");
        return ESP_OK;
    }
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

esp_err_t getScheduleHandler(httpd_req_t* req) {
    schedule::requestRefresh();
    cJSON* json = cJSON_CreateObject();
    const char* state = schedule::state() == schedule::State::Ok ? "ok"
                        : schedule::state() == schedule::State::Busy ? "busy"
                        : schedule::state() == schedule::State::Error ? "error" : "idle";
    cJSON_AddStringToObject(json, "state", state);
    cJSON_AddStringToObject(json, "error", schedule::error());
    cJSON_AddNumberToObject(json, "fetched_at", (double) schedule::fetchedAt());
    cJSON* events = cJSON_AddArrayToObject(json, "events");
    schedule::Talk talks[24];
    size_t n = schedule::copyTalks(talks, 24);
    for (size_t i = 0; i < n; i++) {
        cJSON* talk = cJSON_CreateObject();
        cJSON_AddStringToObject(talk, "name", talks[i].name);
        cJSON_AddStringToObject(talk, "room", talks[i].room);
        cJSON_AddStringToObject(talk, "start", talks[i].start);
        cJSON_AddStringToObject(talk, "end", talks[i].end);
        cJSON_AddBoolToObject(talk, "now", talks[i].now);
        cJSON_AddItemToArray(events, talk);
    }
    sendJson(req, json);
    return ESP_OK;
}

esp_err_t refreshScheduleHandler(httpd_req_t* req) {
    schedule::requestRefresh(true);
    return getScheduleHandler(req);
}

esp_err_t networksHandler(httpd_req_t* req) {
    cJSON* array = cJSON_CreateArray();
    for (const Wifi::Network& network : Wifi::scan()) {
        cJSON* item = cJSON_CreateObject();
        cJSON_AddStringToObject(item, "ssid", network.ssid.c_str());
        cJSON_AddNumberToObject(item, "rssi", network.rssi);
        cJSON_AddBoolToObject(item, "auth", network.secured);
        cJSON_AddItemToArray(array, item);
    }
    sendJson(req, array);
    return ESP_OK;
}

esp_err_t postWifiHandler(httpd_req_t* req) {
    cJSON* json = parseBody(req);
    if (json == nullptr) {
        sendError(req, "invalid JSON");
        return ESP_OK;
    }
    cJSON* ssid = cJSON_GetObjectItemCaseSensitive(json, "ssid");
    cJSON* password = cJSON_GetObjectItemCaseSensitive(json, "password");
    if (!cJSON_IsString(ssid) || ssid->valuestring[0] == 0) {
        cJSON_Delete(json);
        sendError(req, "missing ssid");
        return ESP_OK;
    }
    bool ok = Wifi::set_ssid(ssid->valuestring);
    if (ok && cJSON_IsString(password)) ok = Wifi::set_pass(password->valuestring);
    cJSON_Delete(json);
    if (!ok) {
        sendError(req, "not saved");
        return ESP_OK;
    }
    Wifi::reconnect();
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

// ---- WebSocket ----

void wsHandleMessage(int fd, const char* text) {
    cJSON* json = cJSON_Parse(text);
    if (json == nullptr) return;
    cJSON* type = cJSON_GetObjectItemCaseSensitive(json, "t");
    if (!cJSON_IsString(type)) {
        cJSON_Delete(json);
        return;
    }
    Session session;
    session.id = 1000 + fd;
    session.transport = Transport::Web;
    const char* t = type->valuestring;

    if (!strcmp(t, "cmd")) {
        cJSON* line = cJSON_GetObjectItemCaseSensitive(json, "line");
        cJSON* id = cJSON_GetObjectItemCaseSensitive(json, "id");
        if (cJSON_IsString(line)) {
            std::string reply = shell::execute(line->valuestring, session);
            cJSON* out = cJSON_CreateObject();
            cJSON_AddStringToObject(out, "t", "reply");
            cJSON_AddNumberToObject(out, "id", cJSON_IsNumber(id) ? id->valueint : 0);
            cJSON_AddStringToObject(out, "text", reply.c_str());
            char* encoded = cJSON_PrintUnformatted(out);
            sendWsText(fd, encoded);
            cJSON_free(encoded);
            cJSON_Delete(out);
        }
    } else if (!strcmp(t, "mode")) {
        cJSON* mode = cJSON_GetObjectItemCaseSensitive(json, "mode");
        ModeId id;
        if (cJSON_IsString(mode) && parseMode(mode->valuestring, id)) {
            if (id == ModeId::Ticker && engine.getMode() != ModeId::Ticker) settings.setTickerText("");
            engine.setMode(id);
        }
    } else if (!strcmp(t, "text")) {
        cJSON* textItem = cJSON_GetObjectItemCaseSensitive(json, "text");
        if (cJSON_IsString(textItem)) {
            // the mode event goes first so the ticker mode receives the text
            engine.setMode(ModeId::Ticker);
            engine.setText(textItem->valuestring);
        }
    } else if (!strcmp(t, "draw")) {
        cJSON* points = cJSON_GetObjectItemCaseSensitive(json, "pts");
        if (cJSON_IsArray(points)) {
            // points are [x, y, v] triples
            for (cJSON* point = points->child; point; point = point->next) {
                cJSON* x = point->child;
                cJSON* y = x ? x->next : nullptr;
                cJSON* v = y ? y->next : nullptr;
                if (cJSON_IsNumber(x) && cJSON_IsNumber(y) && cJSON_IsNumber(v)) {
                    engine.setPixel(x->valueint, y->valueint, v->valueint != 0);
                }
            }
        }
    } else if (!strcmp(t, "canvas")) {
        cJSON* action = cJSON_GetObjectItemCaseSensitive(json, "action");
        Event e{};
        if (cJSON_IsString(action)) {
            std::string a = shell::lower(action->valuestring);
            e.a = a == "clear" ? Event::CanvasClear : a == "fill" ? Event::CanvasFill
                  : a == "invert" ? Event::CanvasInvert : a == "random" ? Event::CanvasRandom : -1;
            if (e.a >= 0) {
                e.type = Event::CanvasAction;
                engine.post(e);
            }
        }
    } else if (!strcmp(t, "life")) {
        cJSON* action = cJSON_GetObjectItemCaseSensitive(json, "action");
        cJSON* rule = cJSON_GetObjectItemCaseSensitive(json, "rule");
        cJSON* speed = cJSON_GetObjectItemCaseSensitive(json, "speed");
        cJSON* wrap = cJSON_GetObjectItemCaseSensitive(json, "wrap");
        cJSON* tap = cJSON_GetObjectItemCaseSensitive(json, "tap");
        if (cJSON_IsString(action)) {
            std::string a = shell::lower(action->valuestring);
            Event e{};
            e.type = Event::LifeAction;
            e.a = a == "pause" ? Event::LifePause : a == "play" ? Event::LifePlay
                   : a == "clear" ? Event::LifeClear : Event::LifeRandom;
            engine.post(e);
        } else if (cJSON_IsString(rule)) {
            static const char* rules[] = {"conway", "highlife", "daynight", "seeds", "maze"};
            Event e{};
            e.type = Event::LifeRule;
            for (int i = 0; i < 5; i++) {
                if (!strcasecmp(rule->valuestring, rules[i])) e.a = i;
            }
            engine.post(e);
        } else if (cJSON_IsNumber(speed)) {
            Event e{};
            e.type = Event::LifeSpeed;
            e.a = speed->valueint;
            e.a = std::min(30, std::max(1, e.a));
            engine.post(e);
        } else if (cJSON_IsBool(wrap)) {
            Event e{}; e.type = Event::LifeWrap; e.a = cJSON_IsTrue(wrap) ? 1 : 0; engine.post(e);
        } else if (cJSON_IsArray(tap)) {
            cJSON* x = tap->child;
            cJSON* y = x ? x->next : nullptr;
            if (cJSON_IsNumber(x) && cJSON_IsNumber(y)) {
                Event e{};
                e.type = Event::LifeTap;
                e.a = x->valueint;
                e.b = y->valueint;
                engine.post(e);
            }
        }
    } else if (!strcmp(t, "pong")) {
        cJSON* join = cJSON_GetObjectItemCaseSensitive(json, "join");
        cJSON* dir = cJSON_GetObjectItemCaseSensitive(json, "dir");
        cJSON* leave = cJSON_GetObjectItemCaseSensitive(json, "leave");
        cJSON* action = cJSON_GetObjectItemCaseSensitive(json, "action");
        if (cJSON_IsString(join)) {
            Event e{};
            e.type = Event::PongJoin;
            e.a = !strcmp(join->valuestring, "right") ? 1 : 0;
            e.session = session;
            engine.post(e);
            engine.setMode(ModeId::Pong);
        } else if (cJSON_IsObject(dir)) {
            cJSON* side = cJSON_GetObjectItemCaseSensitive(dir, "side");
            cJSON* d = cJSON_GetObjectItemCaseSensitive(dir, "dir");
            if (cJSON_IsString(side) && cJSON_IsNumber(d)) {
                Event e{};
                e.type = Event::PongDir;
                e.a = !strcmp(side->valuestring, "right") ? 1 : 0;
                e.b = std::min(1, std::max(-1, d->valueint));
                e.session = session;
                engine.post(e);
            }
        } else if (cJSON_IsString(leave)) {
            Event e{};
            e.type = Event::PongLeave;
            e.a = !strcmp(leave->valuestring, "right") ? 1 : 0;
            e.session = session;
            engine.post(e);
        } else if (cJSON_IsString(action) && !strcmp(action->valuestring, "reset")) {
            Event e{};
            e.type = Event::PongReset;
            engine.post(e);
        } else if (cJSON_IsString(action) && (!strcmp(action->valuestring, "pause") || !strcmp(action->valuestring, "resume"))) {
            Event e{};
            e.type = Event::PongOption;
            e.a = !strcmp(action->valuestring, "pause") ? Event::PongPause : Event::PongResume;
            engine.post(e);
        } else if (cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(json, "options"))) {
            static const char* names[3][3] = {{"slow", "normal", "fast"}, {"short", "normal", "long"}, {"easy", "normal", "hard"}};
            const char* keys[] = {"speed", "paddle", "cpu"};
            cJSON* options = cJSON_GetObjectItemCaseSensitive(json, "options");
            for (int option = 0; option < 3; option++) {
                cJSON* value = cJSON_GetObjectItemCaseSensitive(options, keys[option]);
                if (!cJSON_IsString(value)) continue;
                for (int v = 0; v < 3; v++) {
                    if (!strcasecmp(value->valuestring, names[option][v])) {
                        Event e{};
                        e.type = Event::PongOption;
                        e.a = option;
                        e.b = v;
                        engine.post(e);
                    }
                }
            }
            cJSON* score = cJSON_GetObjectItemCaseSensitive(options, "score");
            if (cJSON_IsNumber(score)) {
                Event e{};
                e.type = Event::PongOption;
                e.a = Event::PongScore;
                e.b = std::min(99, std::max(0, score->valueint));
                engine.post(e);
            }
        }
    } else if (!strcmp(t, "clock")) {
        cJSON* options = cJSON_GetObjectItemCaseSensitive(json, "options");
        if (cJSON_IsObject(options)) {
            cJSON* hours12 = cJSON_GetObjectItemCaseSensitive(options, "hours12");
            cJSON* delay = cJSON_GetObjectItemCaseSensitive(options, "delay");
            cJSON* direction = cJSON_GetObjectItemCaseSensitive(options, "direction");
            Event e{};
            e.type = Event::ClockOption;
            if (cJSON_IsBool(hours12)) {
                e.a = Event::ClockHours12;
                e.b = cJSON_IsTrue(hours12) ? 1 : 0;
                engine.post(e);
            }
            if (cJSON_IsNumber(delay)) {
                e.a = Event::ClockDelay;
                e.b = std::min(250, std::max(10, delay->valueint));
                engine.post(e);
            }
            if (cJSON_IsString(direction)) {
                e.a = Event::ClockDirection;
                e.b = !strcasecmp(direction->valuestring, "down") ? 1 : 0;
                engine.post(e);
            }
        }
    } else if (!strcmp(t, "led")) {
        cJSON* r = cJSON_GetObjectItemCaseSensitive(json, "r");
        cJSON* g = cJSON_GetObjectItemCaseSensitive(json, "g");
        cJSON* b = cJSON_GetObjectItemCaseSensitive(json, "b");
        cJSON* fade = cJSON_GetObjectItemCaseSensitive(json, "fade");
        if (cJSON_IsNumber(r) && cJSON_IsNumber(g) && cJSON_IsNumber(b)) {
            leds::setColor(r->valueint, g->valueint, b->valueint);
        }
        if (cJSON_IsString(fade)) {
            int mode = leds::parseFade(fade->valuestring);
            if (mode >= 0) leds::setFade(mode);
        }
    }

    cJSON_Delete(json);
}

esp_err_t wsHandler(httpd_req_t* req) {
    if (req->method == HTTP_GET) {
        int fd = httpd_req_to_sockfd(req);
        if (fd >= 0 && fd <= kMaxFd) wsClient[fd] = true;
        clientCount++;
        ESP_LOGI(TAG, "websocket opened (fd %d)", fd);
        // hello + the current frame, so a new client sees the panel at once
        cJSON* hello = cJSON_CreateObject();
        cJSON_AddStringToObject(hello, "t", "hello");
        cJSON_AddNumberToObject(hello, "w", engine.getWidth());
        cJSON_AddNumberToObject(hello, "h", Frame::kHeight);
        cJSON_AddNumberToObject(hello, "nodes", layout::master() ? layout::boards() : 1);
        cJSON_AddNumberToObject(hello, "board", layout::address());
        cJSON_AddNumberToObject(hello, "boards", layout::boards());
        cJSON_AddNumberToObject(hello, "panels_per_node", layout::panelsPerBoard());
        cJSON_AddNumberToObject(hello, "panel_w", layout::kModuleWidth);
        cJSON_AddStringToObject(hello, "version", FD_VERSION);
        char* text = cJSON_PrintUnformatted(hello);
        httpd_ws_frame_t packet = {};
        packet.type = HTTPD_WS_TYPE_TEXT;
        packet.payload = (uint8_t*) text;
        packet.len = strlen(text);
        esp_err_t result = httpd_ws_send_frame(req, &packet);
        cJSON_free(text);
        cJSON_Delete(hello);

        std::vector<uint8_t> frame;
        engine.getFrame(frame);
        packet.payload = frame.data();
        packet.len = frame.size();
        packet.type = HTTPD_WS_TYPE_BINARY;
        httpd_ws_send_frame(req, &packet);
        return result;
    }

    httpd_ws_frame_t packet = {};
    esp_err_t ret = httpd_ws_recv_frame(req, &packet, 0);
    if (ret != ESP_OK) return ret;
    if (packet.len == 0 || packet.len > 2048 || packet.type != HTTPD_WS_TYPE_TEXT) {
        return ESP_OK;   // binary or empty frames from clients are ignored
    }
    uint8_t* buffer = (uint8_t*) malloc(packet.len + 1);
    if (buffer == nullptr) return ESP_ERR_NO_MEM;
    packet.payload = buffer;
    ret = httpd_ws_recv_frame(req, &packet, packet.len);
    if (ret == ESP_OK) {
        buffer[packet.len] = 0;
        wsHandleMessage(httpd_req_to_sockfd(req), (char*) buffer);
    }
    free(buffer);
    return ret;
}

// ---- periodic state broadcast and frame pushes ----

void sendStateWork(void*) {
    cJSON* json = stateJson();
    char* text = cJSON_PrintUnformatted(json);
    for (int fd = 0; fd <= kMaxFd; fd++) {
        if (wsClient[fd]) sendWsText(fd, text);
    }
    cJSON_free(text);
    cJSON_Delete(json);
}

void sendFrameWork(void*) {
    const size_t size = layout::frameBytes();
    while (true) {
        taskENTER_CRITICAL(&frameMux);
        uint32_t seq = frameSeq;
        if (seq == frameSent) {
            frameQueued = false;    // nothing newer came in while we sent
            taskEXIT_CRITICAL(&frameMux);
            return;
        }
        // take the newest frame and hand the engine the other buffer
        uint8_t* buffer = frameSending;
        frameSending = frameLatest;
        frameLatest = buffer;
        taskEXIT_CRITICAL(&frameMux);

        for (int fd = 0; fd <= kMaxFd; fd++) {
            if (wsClient[fd]) sendWsFrameTo(fd, buffer, size);
        }
        frameSent = seq;
    }
}

void frameSink(const uint8_t* data, size_t len) {
    if (frameLatest == nullptr || len > layout::kMaxFrameBytes) return;
    taskENTER_CRITICAL(&frameMux);
    memcpy(frameLatest, data, len);
    frameSeq++;
    bool queue = !frameQueued;
    frameQueued = true;
    taskEXIT_CRITICAL(&frameMux);
    if (queue && httpd_queue_work(server, sendFrameWork, nullptr) != ESP_OK) {
        taskENTER_CRITICAL(&frameMux);
        frameQueued = false;
        taskEXIT_CRITICAL(&frameMux);
    }
}

void stateTimer(void*) {
    httpd_queue_work(server, sendStateWork, nullptr);
}

esp_err_t redirectHandler(httpd_req_t* req) {
    Settings s = settings.get();
    char location[80];
    if (Wifi::is_ap()) {
        snprintf(location, sizeof(location), "http://%s/", Wifi::get_ip().c_str());
    } else {
        snprintf(location, sizeof(location), "http://%s.local/", s.hostname);
    }
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", location);
    httpd_resp_sendstr(req, "");
    return ESP_OK;
}

esp_err_t notFoundHandler(httpd_req_t* req) {
    httpd_resp_set_status(req, "404 Not Found");
    httpd_resp_sendstr(req, "404");
    return ESP_OK;
}

void closeHook(httpd_handle_t, int fd) {
    if (fd >= 0 && fd <= kMaxFd && wsClient[fd]) {
        wsClient[fd] = false;
        clientCount--;
        // the session is gone: free its paddles
        Session session;
        session.id = 1000 + fd;
        session.transport = Transport::Web;
        for (int side = 0; side < 2; side++) {
            Event e{};
            e.type = Event::PongLeave;
            e.a = side;
            e.session = session;
            engine.post(e);
        }
        ESP_LOGI(TAG, "websocket closed (fd %d)", fd);
    }
}

}  // namespace

void start() {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;
    config.max_open_sockets = 8;
    config.max_uri_handlers = 24;
    // a client that stopped reading must not hold up the others for long
    config.send_wait_timeout = 1;
    config.recv_wait_timeout = 5;
    config.lru_purge_enable = true;
    config.stack_size = 8192;
    config.uri_match_fn = httpd_uri_match_wildcard;
    config.close_fn = closeHook;
    ESP_ERROR_CHECK(httpd_start(&server, &config));

    frameLatest = (uint8_t*) malloc(layout::kMaxFrameBytes);
    frameSending = (uint8_t*) malloc(layout::kMaxFrameBytes);
    engine.setFrameSink(frameSink);

    const httpd_uri_t uris[] = {
        {"/", HTTP_GET, indexHandler, nullptr, false, false, nullptr},
        {"/index.html", HTTP_GET, indexHandler, nullptr, false, false, nullptr},
        {"/api/status", HTTP_GET, statusHandler, nullptr, false, false, nullptr},
        {"/api/settings", HTTP_GET, getSettingsHandler, nullptr, false, false, nullptr},
        {"/api/settings", HTTP_PUT, putSettingsHandler, nullptr, false, false, nullptr},
        {"/api/mode", HTTP_POST, postModeHandler, nullptr, false, false, nullptr},
        {"/api/cmd", HTTP_POST, postCmdHandler, nullptr, false, false, nullptr},
        {"/api/frame", HTTP_GET, getFrameHandler, nullptr, false, false, nullptr},
        {"/api/canvas/frame", HTTP_PUT, putCanvasFrameHandler, nullptr, false, false, nullptr},
        {"/api/schedule", HTTP_GET, getScheduleHandler, nullptr, false, false, nullptr},
        {"/api/schedule/refresh", HTTP_POST, refreshScheduleHandler, nullptr, false, false, nullptr},
        {"/api/networks", HTTP_GET, networksHandler, nullptr, false, false, nullptr},
        {"/api/wifi", HTTP_POST, postWifiHandler, nullptr, false, false, nullptr},
        {"/ws", HTTP_GET, wsHandler, nullptr, true, true, nullptr},
        // captive portal: Android, iOS, Firefox and Windows probes
        {"/generate_204", HTTP_GET, redirectHandler, nullptr, false, false, nullptr},
        {"/hotspot-detect.html", HTTP_GET, redirectHandler, nullptr, false, false, nullptr},
        {"/canonical.html", HTTP_GET, redirectHandler, nullptr, false, false, nullptr},
        {"/connecttest.txt", HTTP_GET, redirectHandler, nullptr, false, false, nullptr},
        {"/ncsi.txt", HTTP_GET, redirectHandler, nullptr, false, false, nullptr},
        {"/favicon.ico", HTTP_GET, notFoundHandler, nullptr, false, false, nullptr},
        {"/**", HTTP_GET, notFoundHandler, nullptr, false, false, nullptr},
    };
    // entries are {uri, method, handler, ctx, is_websocket, handle_ws_control_frames, subprotocol}
    for (const httpd_uri_t& uri : uris) {
        ESP_ERROR_CHECK(httpd_register_uri_handler(server, &uri));
    }

    // live state for all websocket clients, five times a second
    esp_timer_handle_t timer;
    esp_timer_create_args_t timerConfig = {};
    timerConfig.callback = stateTimer;
    timerConfig.name = "ws-state";
    ESP_ERROR_CHECK(esp_timer_create(&timerConfig, &timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(timer, 200000));
}

}  // namespace fd::http
