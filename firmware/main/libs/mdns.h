#pragma once

#include <mdns.h>

// Advertises the board as <hostname>.local with the web UI and telnet
// services.  Call after the default event loop exists.
inline void start_mdns_service(const char* hostname) {
    ESP_ERROR_CHECK(mdns_init());
    ESP_ERROR_CHECK(mdns_hostname_set(hostname));
    ESP_ERROR_CHECK(mdns_instance_name_set("Flipdot Controller"));
    mdns_txt_item_t web[] = {{"path", "/"}};
    mdns_txt_item_t telnet[] = {{"login", "none"}};
    mdns_txt_item_t legacy[] = {{"protocol", "flipdot-binary"}};
    mdns_service_add(nullptr, "http", "_tcp", 80, web, 1);
    mdns_service_add(nullptr, "telnet", "_tcp", 23, telnet, 1);
    mdns_service_add(nullptr, "flipdot", "_tcp", 3000, legacy, 1);
}
