#ifndef WIFI_H_
#define WIFI_H_

#include <esp_wifi.h>
#include <string>
#include <vector>

using namespace std;

// Station with a fallback: without stored credentials the board opens an open
// access point so the web UI can be used to configure it.
namespace Wifi {

    struct Network {
        string ssid;
        int rssi;
        bool secured;
    };

    void setup();

    string get_ip();
    bool is_ap();             // running as access point

    string get_ssid();
    bool set_ssid(string ssid);
    string get_pass();
    bool set_pass(string pass);

    bool enable();
    bool disable();
    bool is_enabled();
    bool is_connected();
    int rssi();

    // Blocking scan, about two seconds.  Empty in access point mode.
    vector<Network> scan();

    // Connects again with the stored credentials.  In access point mode this
    // restarts the board, because the Wi-Fi mode is fixed until then.
    void reconnect();

}

#endif //WIFI_H_
