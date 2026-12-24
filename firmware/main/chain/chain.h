#pragma once

#include <stddef.h>
#include <stdint.h>
#include <freertos/FreeRTOS.h>

#include "../layout.h"

namespace fd::chain {

// RS485 bus between boards.  One master owns the virtual display and hands
// every slave its slice, slaves only display what they are told.  See
// docs/PROTOCOL.md for the wire format.

enum class Role : uint8_t { Off = 0, Master, Slave };

enum PacketType : uint8_t {
    FRAME = 0x01,   // one board's slice, sliceBytes() bytes
    CLEAR = 0x02,
    FILL = 0x03,
    PING = 0x04,
    PONG = 0x05,
    ACK = 0x81,
    NACK = 0x82,
};

constexpr uint8_t kBroadcast = 0;
constexpr size_t kMaxPayload = 8 * 28 * 16 / 8;   // a board with eight modules

// Configures the UART from the topology; a no-op without an RS485 chain.
void init();

// Size of one board's slice in a FRAME packet.
inline size_t sliceBytes() { return layout::boardBytes(); }

Role role();
const char* roleName();
uint8_t address();

// ---- master side ----

// Sends a packet and waits up to `wait_ms` for a one byte answer.
// Returns the answer byte or 0 on timeout / write error.  `reply` may be null.
uint8_t send(uint8_t addr, uint8_t type, const uint8_t* payload, size_t len, uint32_t wait_ms);

// True if the slave answered during the last two seconds.
bool online(uint8_t addr);
void setOnline(uint8_t addr, bool isOnline);

// True if the slave did not answer recently; its slice is skipped for two
// seconds so a missing board does not stall every frame.
bool skip(uint8_t addr);

// ---- slave side ----

// Task that feeds the engine with the slices the master sends.  Call after
// the engine is started.  No-op unless the role is Slave.
void startSlaveReceiver();

// Blocks up to `timeout` ticks for a packet.  Returns 1 on success, 0 on
// timeout, -1 on a framing error (the buffer is resynchronised).
int receive(uint8_t& addr, uint8_t& type, uint8_t* payload, size_t& len, TickType_t timeout);

void reply(uint8_t addr, uint8_t type);

}  // namespace fd::chain
