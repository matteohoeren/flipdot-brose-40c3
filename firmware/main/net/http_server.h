#pragma once

#include <cJSON.h>
#include <esp_http_server.h>

namespace fd::http {
// REST API, WebSocket and the embedded web UI on port 80.
void start();
// Sends `json` as the answer to `req` and deletes it.
void sendJson(httpd_req_t* req, cJSON* json, int status = 200);
void sendError(httpd_req_t* req, const char* message);
}  // namespace fd::http
