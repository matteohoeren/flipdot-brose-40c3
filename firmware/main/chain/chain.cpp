#include "chain.h"

#include <string.h>
#include <driver/uart.h>
#include <esp_timer.h>
#include <esp_log.h>
#include <freertos/FreeRTOS.h>

#include "../board.h"
#include "../engine/engine.h"
#include <freertos/task.h>

#define TAG "chain"

namespace fd::chain {

namespace {

constexpr uint8_t kSync0 = 0xA5;
constexpr uint8_t kSync1 = 0x5A;
constexpr int kBaud = 115200;
constexpr int kHeaderBytes = 5;      // sync0 sync1 type addr len
constexpr int kCrcBytes = 2;
constexpr int64_t kOnlineWindowUs = 2 * 1000 * 1000;

Role current_role = Role::Off;
uint8_t current_address = 1;
bool alive[9] = {};
int64_t last_failed[9] = {};

uint16_t crc16(const uint8_t* data, size_t len, uint16_t crc = 0xFFFF) {
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
        }
    }
    return crc;
}

void writeRaw(const uint8_t* data, size_t len) {
    uart_write_bytes(board::kRs485Uart, data, len);
    // the driver keeps DE asserted until the FIFO is empty; only after this
    // may we expect an answer on the bus
    uart_wait_tx_done(board::kRs485Uart, pdMS_TO_TICKS(100));
}

int readExact(uint8_t* buf, size_t len, TickType_t deadline) {
    size_t got = 0;
    while (got < len) {
        TickType_t now = xTaskGetTickCount();
        if (now >= deadline) return 0;
        int n = uart_read_bytes(board::kRs485Uart, buf + got, len - got, deadline - now);
        if (n < 0) return 0;
        got += (size_t) n;
    }
    return 1;
}

}  // namespace

Role role() { return current_role; }
const char* roleName() {
    switch (current_role) {
        case Role::Master: return "master";
        case Role::Slave: return "slave";
        default: return "off";
    }
}

uint8_t address() { return current_address; }

void init() {
    // the RS485 bus is only used in a chain with more than one board
    Role role = !layout::master() ? Role::Slave : (layout::boards() > 1 ? Role::Master : Role::Off);
    current_role = role;
    current_address = layout::address();
    if (role == Role::Off) return;

    uart_config_t config = {};
    config.baud_rate = kBaud;
    config.data_bits = UART_DATA_8_BITS;
    config.parity = UART_PARITY_DISABLE;
    config.stop_bits = UART_STOP_BITS_1;
    config.flow_ctrl = UART_HW_FLOWCTRL_DISABLE;
    config.source_clk = UART_SCLK_DEFAULT;

    ESP_ERROR_CHECK(uart_driver_install(board::kRs485Uart, 1024, 0, 0, nullptr, 0));
    ESP_ERROR_CHECK(uart_param_config(board::kRs485Uart, &config));
    // RTS drives the DE pin of the SP3485, the transceiver only listens while
    // nothing is being transmitted.
    ESP_ERROR_CHECK(uart_set_pin(board::kRs485Uart, board::kRs485Tx, board::kRs485Rx,
                                 board::kRs485De, UART_PIN_NO_CHANGE));
    ESP_ERROR_CHECK(uart_set_mode(board::kRs485Uart, UART_MODE_RS485_HALF_DUPLEX));
    ESP_LOGI(TAG, "RS485 %s, board %u of %u", role == Role::Master ? "master" : "slave", current_address,
             layout::boards());
}

// A board counts as online from its first answer until a packet to it times
// out, so a static picture does not make the chain look dead.
void setOnline(uint8_t addr, bool isOnline) {
    if (addr > 8) return;
    alive[addr] = isOnline;
    if (isOnline) last_failed[addr] = 0;
}

bool online(uint8_t addr) {
    if (addr > 8) return false;
    return alive[addr];
}

bool skip(uint8_t addr) {
    if (addr > 8) return true;
    return !online(addr) && last_failed[addr] != 0 && esp_timer_get_time() - last_failed[addr] < kOnlineWindowUs;
}

void reply(uint8_t addr, uint8_t type) {
    uint8_t packet[kHeaderBytes + kCrcBytes];
    packet[0] = kSync0;
    packet[1] = kSync1;
    packet[2] = type;
    packet[3] = addr;
    packet[4] = 0;
    uint16_t crc = crc16(packet + 2, 3);
    packet[5] = (uint8_t) crc;
    packet[6] = (uint8_t) (crc >> 8);
    writeRaw(packet, sizeof(packet));
}

uint8_t send(uint8_t addr, uint8_t type, const uint8_t* payload, size_t len, uint32_t wait_ms) {
    if (len > kMaxPayload) return 0;

    uint8_t packet[kHeaderBytes + kMaxPayload + kCrcBytes];
    packet[0] = kSync0;
    packet[1] = kSync1;
    packet[2] = type;
    packet[3] = addr;
    packet[4] = (uint8_t) len;
    if (len) memcpy(packet + kHeaderBytes, payload, len);
    uint16_t crc = crc16(packet + 2, 3 + len);
    packet[kHeaderBytes + len] = (uint8_t) crc;
    packet[kHeaderBytes + len + 1] = (uint8_t) (crc >> 8);
    writeRaw(packet, kHeaderBytes + len + kCrcBytes);

    if (addr == kBroadcast || wait_ms == 0) return 1;

    // drop our own echo (RX sees the transmitted bytes if the receiver is not
    // disabled by hardware) before waiting for the answer
    uint8_t answer = 0;
    TickType_t deadline = xTaskGetTickCount() + pdMS_TO_TICKS(wait_ms);
    while (xTaskGetTickCount() < deadline) {
        if (readExact(&answer, 1, deadline) != 1) return 0;
        if (answer == ACK || answer == PONG || answer == NACK) {
            setOnline(addr, true);
            return answer;
        }
    }
    setOnline(addr, false);
    if (addr <= 8) last_failed[addr] = esp_timer_get_time();
    return 0;
}

int receive(uint8_t& addr, uint8_t& type, uint8_t* payload, size_t& len, TickType_t timeout) {
    TickType_t deadline = xTaskGetTickCount() + timeout;
    uint8_t header[kHeaderBytes];

    // resynchronise on the sync bytes
    while (true) {
        if (readExact(header, 1, deadline) != 1) return 0;
        if (header[0] != kSync0) continue;
        if (readExact(header + 1, 1, deadline) != 1) return 0;
        if (header[1] != kSync1) {
            // the second byte might be a new sync0
            if (header[1] == kSync0) {
                if (readExact(header + 1, 1, deadline) != 1) return 0;
                if (header[1] != kSync1) continue;
            } else {
                continue;
            }
        }
        break;
    }

    if (readExact(header + 2, kHeaderBytes - 2, deadline) != 1) return 0;
    type = header[2];
    addr = header[3];
    len = header[4];
    if (len > kMaxPayload) return -1;

    uint8_t buffer[kMaxPayload + kCrcBytes];
    if (readExact(buffer, len + kCrcBytes, deadline) != 1) return -1;

    uint16_t crc = crc16(buffer, len, crc16(header + 2, 3));
    uint16_t received = buffer[len] | (buffer[len + 1] << 8);
    if (crc != received) {
        ESP_LOGW(TAG, "CRC error from %u", addr);
        return -1;
    }
    if (len) memcpy(payload, buffer, len);
    return 1;
}

namespace {

void slaveTask(void*) {
    uint8_t payload[kMaxPayload];
    while (true) {
        uint8_t addr, type;
        size_t len = 0;
        int result = receive(addr, type, payload, len, portMAX_DELAY);
        if (result != 1) continue;
        if (addr != current_address && addr != kBroadcast) continue;

        const size_t bytes = sliceBytes();
        Event e{};
        e.type = Event::ExternalFrame;
        e.data = new uint8_t[bytes]();
        switch (type) {
            case FRAME:
                // a wrong length is a broken packet: show a blank slice, not old memory
                if (len == bytes) memcpy(e.data, payload, bytes);
                else ESP_LOGW(TAG, "FRAME with length %u, expected %u", (unsigned) len, (unsigned) bytes);
                break;
            case CLEAR:
                memset(e.data, 0, bytes);
                break;
            case FILL:
                memset(e.data, 0xFF, bytes);
                break;
            case PING:
                delete[] e.data;
                if (addr != kBroadcast) reply(addr, PONG);
                continue;
            default:
                delete[] e.data;
                continue;
        }
        // acknowledge first, the panel may need a moment
        if (addr != kBroadcast) reply(addr, ACK);
        if (!engine.post(e)) delete[] e.data;
    }
}

}  // namespace

void startSlaveReceiver() {
    if (current_role != Role::Slave) return;
    xTaskCreatePinnedToCore(slaveTask, "chain-rx", 4096, nullptr, 5, nullptr, 0);
}

}  // namespace fd::chain
