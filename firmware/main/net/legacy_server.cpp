#include "legacy_server.h"

#include <string.h>

#include <esp_log.h>
#include <lwip/sockets.h>

#include "../commandinterpreter.h"

#define TAG "legacy"

namespace fd::legacy {

namespace {

constexpr int kPort = 3000;
constexpr int kMaxSessions = 3;

struct Session {
    int fd = -1;
    CommandInterpreter* interpreter = nullptr;
};

Session sessions[kMaxSessions];

// The interpreter reports through plain functions, the session rides along
// as the context pointer.
void respond(void* ctx, const uint8_t* data, size_t len) {
    Session* session = (Session*) ctx;
    size_t offset = 0;
    while (offset < len) {
        int sent = send(session->fd, data + offset, len - offset, 0);
        if (sent <= 0) break;
        offset += (size_t) sent;
    }
}

void closeConnection(void* ctx) {
    Session* session = (Session*) ctx;
    if (session->fd >= 0) {
        shutdown(session->fd, 0);
        close(session->fd);
        session->fd = -1;
    }
}

void closeSession(Session& session) {
    closeConnection(&session);
    delete session.interpreter;
    session.interpreter = nullptr;
}

void task(void*) {
    int listenFd = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    struct sockaddr_in address = {};
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_family = AF_INET;
    address.sin_port = htons(kPort);
    int flag = 1;
    setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, &flag, sizeof(flag));
    if (listenFd < 0 || bind(listenFd, (struct sockaddr*) &address, sizeof(address)) != 0 ||
        listen(listenFd, kMaxSessions) != 0) {
        ESP_LOGE(TAG, "cannot listen on port %d", kPort);
        vTaskDelete(nullptr);
    }
    ESP_LOGI(TAG, "listening on port %d", kPort);

    fd_set readFds;
    uint8_t buffer[64];

    while (true) {
        FD_ZERO(&readFds);
        FD_SET(listenFd, &readFds);
        int maxFd = listenFd;
        for (Session& session : sessions) {
            if (session.fd >= 0) {
                FD_SET(session.fd, &readFds);
                if (session.fd > maxFd) maxFd = session.fd;
            }
        }
        if (select(maxFd + 1, &readFds, nullptr, nullptr, nullptr) < 0) continue;

        if (FD_ISSET(listenFd, &readFds)) {
            int fd = accept(listenFd, nullptr, nullptr);
            if (fd >= 0) {
                Session* free = nullptr;
                for (Session& session : sessions) {
                    if (session.fd < 0) free = &session;
                }
                if (free == nullptr) {
                    close(fd);
                } else {
                    free->fd = fd;
                    free->interpreter = new CommandInterpreter(512, free, &respond, &closeConnection);
                }
            }
        }

        for (Session& session : sessions) {
            if (session.fd < 0 || !FD_ISSET(session.fd, &readFds)) continue;
            int len = recv(session.fd, buffer, sizeof(buffer), 0);
            if (len <= 0) {
                ESP_LOGD(TAG, "connection closed");
                closeSession(session);
            } else {
                session.interpreter->queue(buffer, (size_t) len);
                while (session.interpreter->process()) {
                    // process() may close the socket through the close handler
                }
                if (session.fd < 0) {
                    delete session.interpreter;
                    session.interpreter = nullptr;
                }
            }
        }
    }
}

}  // namespace

void start() {
    xTaskCreatePinnedToCore(task, "legacy-tcp", 4096, nullptr, 4, nullptr, 0);
}

}  // namespace fd::legacy
