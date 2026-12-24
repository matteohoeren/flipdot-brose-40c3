#include "servers.h"

#include <ctype.h>
#include <string.h>

#include <driver/uart.h>
#include <esp_log.h>
#include <lwip/sockets.h>

#include "../chain/chain.h"
#include "../libs/nvs.h"
#include "../settings.h"
#include "shell.h"

#define TAG "servers"

namespace fd::servers {

namespace {

constexpr int kTelnetPort = 23;
constexpr int kUdpPort = 3333;
constexpr int kMaxSessions = 4;
constexpr size_t kLineLength = 300;

// Telnet protocol bytes
constexpr uint8_t IAC = 255;
constexpr uint8_t WILL = 251;
constexpr uint8_t WONT = 252;
constexpr uint8_t DO = 253;
constexpr uint8_t DONT = 254;
constexpr uint8_t SUPPRESS_GO_AHEAD = 3;

int nextSessionId = 1;

struct TelnetSession {
    int fd = -1;
    int id = 0;
    std::string line;
    int iacState = 0;   // telnet command parser: 0 data, 1 after IAC, 2 after IAC + WILL/WONT/DO/DONT
};

TelnetSession sessions[kMaxSessions];

void sendAll(int fd, const char* data, size_t len) {
    while (len > 0) {
        int sent = send(fd, data, len, 0);
        if (sent <= 0) return;
        data += sent;
        len -= (size_t) sent;
    }
}

void sendString(int fd, const std::string& text) {
    sendAll(fd, text.data(), text.size());
}

void sendLine(int fd, const char* text) {
    sendAll(fd, text, strlen(text));
    sendAll(fd, "\r\n", 2);
}

bool handleLine(TelnetSession& session, const std::string& line) {
    Session who;
    who.id = session.id;
    who.transport = Transport::Telnet;
    std::string reply = shell::execute(line, who);
    // line endings for a terminal
    for (size_t i = 0; i < reply.size(); i++) {
        if (reply[i] == '\n' && (i == 0 || reply[i - 1] != '\r')) reply.insert(i, "\r");
    }
    sendString(session.fd, reply);
    sendAll(session.fd, "> ", 2);
    return true;
}

void closeSession(TelnetSession& session) {
    if (session.fd < 0) return;
    // the session is gone: free its paddles
    Session who;
    who.id = session.id;
    who.transport = Transport::Telnet;
    for (int side = 0; side < 2; side++) {
        Event e{};
        e.type = Event::PongLeave;
        e.a = side;
        e.session = who;
        engine.post(e);
    }
    close(session.fd);
    session.fd = -1;
    ESP_LOGI(TAG, "telnet session closed");
}

// Minimal negotiation: we echo what the user types (the client must not),
// and we want characters as they come, not line by line.
void negotiate(TelnetSession& session) {
    const uint8_t commands[] = {
        IAC, WILL, SUPPRESS_GO_AHEAD,
        IAC, WILL, 1,   // echo: we echo, the client must not
        IAC, DONT, 24,  // terminal type
        IAC, WONT, 34,  // linemode: characters as they are typed
    };
    sendAll(session.fd, (const char*) commands, sizeof(commands));
}

void telnetFeed(TelnetSession& session, const char* data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        uint8_t c = (uint8_t) data[i];
        if (session.iacState == 0 && c == IAC) {
            session.iacState = 1;
            continue;
        }
        if (session.iacState == 1) {
            // WILL/WONT/DO/DONT carry one more option byte
            session.iacState = (c >= WILL && c <= DONT) ? 2 : 0;
            continue;
        }
        if (session.iacState == 2) {
            session.iacState = 0;
            continue;
        }

        if (c == '\r' || c == '\n') {
            if (!session.line.empty() || c == '\r') {
                sendAll(session.fd, "\r\n", 2);
                if (!session.line.empty()) {
                    std::string line = session.line;
                    session.line.clear();
                    if (line == "exit" || line == "quit") {
                        closeSession(session);
                        return;
                    }
                    handleLine(session, line);
                }
            }
            continue;
        }
        if (c == 0x7F || c == 0x08) {
            if (!session.line.empty()) {
                session.line.pop_back();
                sendAll(session.fd, "\b \b", 3);
            }
            continue;
        }
        if (c < 32) continue;
        if (session.line.size() >= kLineLength) continue;
        session.line += (char) c;
        sendAll(session.fd, (const char*) &c, 1);   // echo
    }
}

void telnetTask(void*) {
    int listenFd = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    struct sockaddr_in address = {};
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_family = AF_INET;
    address.sin_port = htons(kTelnetPort);
    int flag = 1;
    setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, &flag, sizeof(flag));
    if (listenFd < 0 || bind(listenFd, (struct sockaddr*) &address, sizeof(address)) != 0 ||
        listen(listenFd, kMaxSessions) != 0) {
        ESP_LOGE(TAG, "telnet: cannot listen on port %d", kTelnetPort);
        vTaskDelete(nullptr);
    }

    fd_set readFds;
    char buffer[128];

    while (true) {
        FD_ZERO(&readFds);
        FD_SET(listenFd, &readFds);
        int maxFd = listenFd;
        for (TelnetSession& session : sessions) {
            if (session.fd >= 0) {
                FD_SET(session.fd, &readFds);
                if (session.fd > maxFd) maxFd = session.fd;
            }
        }
        int ready = select(maxFd + 1, &readFds, nullptr, nullptr, nullptr);
        if (ready < 0) continue;

        if (FD_ISSET(listenFd, &readFds)) {
            int fd = accept(listenFd, nullptr, nullptr);
            if (fd >= 0) {
                TelnetSession* free = nullptr;
                for (TelnetSession& session : sessions) {
                    if (session.fd < 0) free = &session;
                }
                if (free == nullptr) {
                    sendLine(fd, "flipdot: too many sessions, try again later");
                    close(fd);
                } else {
                    free->fd = fd;
                    free->id = 100 + nextSessionId++;
                    free->line.clear();
                    negotiate(*free);
                    ESP_LOGI(TAG, "telnet session %d opened", free->id);
                    sendLine(fd, "flipdot-brose, type 'help' for commands, 'exit' to leave");
                    sendAll(fd, "> ", 2);
                }
            }
        }

        for (TelnetSession& session : sessions) {
            if (session.fd < 0 || !FD_ISSET(session.fd, &readFds)) continue;
            int len = recv(session.fd, buffer, sizeof(buffer), 0);
            if (len <= 0) {
                closeSession(session);
            } else {
                telnetFeed(session, buffer, (size_t) len);
            }
        }
    }
}

void udpTask(void*) {
    int fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
    struct sockaddr_in address = {};
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_family = AF_INET;
    address.sin_port = htons(kUdpPort);
    if (fd < 0 || bind(fd, (struct sockaddr*) &address, sizeof(address)) != 0) {
        ESP_LOGE(TAG, "udp: cannot listen on port %d", kUdpPort);
        vTaskDelete(nullptr);
    }

    char buffer[512];
    while (true) {
        struct sockaddr_in source;
        socklen_t sourceLen = sizeof(source);
        int len = recvfrom(fd, buffer, sizeof(buffer) - 1, 0, (struct sockaddr*) &source, &sourceLen);
        if (len <= 0) continue;
        buffer[len] = 0;
        Session who;
        who.transport = Transport::Udp;
        std::string reply = shell::execute(buffer, who);
        if (!reply.empty()) sendto(fd, reply.data(), reply.size(), 0, (struct sockaddr*) &source, sourceLen);
    }
}

void consoleFeed(std::string& line, const char* data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        char c = data[i];
        if (c == '\r' || c == '\n') {
            if (!line.empty()) {
                Session who;
                who.id = 50;
                who.transport = Transport::Serial;
                std::string command = line;
                line.clear();
                printf("\n");
                std::string reply = shell::execute(command, who);
                printf("%s", reply.c_str());
            }
            printf("> ");
            fflush(stdout);
        } else if (c == 0x7F || c == 0x08) {
            if (!line.empty()) {
                line.pop_back();
                printf("\b \b");
                fflush(stdout);
            }
        } else if ((unsigned char) c >= 32 && line.size() < kLineLength) {
            line += c;
            printf("%c", c);
            fflush(stdout);
        }
    }
}

void consoleTask(void*) {
    // UART0 is the USB serial converter on the board; the driver is only
    // used for receiving, output goes through printf as before.
    ESP_ERROR_CHECK(uart_driver_install(UART_NUM_0, 512, 0, 0, nullptr, 0));
    std::string line;
    char buffer[64];
    printf("\n> ");
    fflush(stdout);
    while (true) {
        int len = uart_read_bytes(UART_NUM_0, buffer, sizeof(buffer), portMAX_DELAY);
        if (len > 0) consoleFeed(line, buffer, (size_t) len);
    }
}

}  // namespace

void start(bool withConsole) {
    xTaskCreatePinnedToCore(telnetTask, "telnet", 4096, nullptr, 4, nullptr, 0);
    xTaskCreatePinnedToCore(udpTask, "udp-cmd", 4096, nullptr, 4, nullptr, 0);
    if (withConsole) xTaskCreatePinnedToCore(consoleTask, "console", 4096, nullptr, 4, nullptr, 0);
}

}  // namespace fd::servers
