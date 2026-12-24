#pragma once

// How the virtual display is built from the hardware.  Two topologies exist
// and they exclude each other:
//
//   module chain  one board addresses 1..8 Brose modules on its panel bus
//                 (28 x 16 dots each)
//
//   RS485 chain   several boards on the RS485 bus, each with a single module.
//                 Board 1 is the master: it runs the modes and the web UI
//                 and hands every other board its slice.
//
// Combining both (a board with 8 modules inside an RS485 chain) is left for
// later; the code already slices per board, so only `panelsPerBoard()` and
// the settings UI would have to grow.

#include <string.h>
#include <strings.h>
#include <stddef.h>

#include "settings.h"

namespace fd::layout {

constexpr int kModuleWidth = 28;
constexpr int kModuleHeight = 16;
constexpr int kMaxPanels = 8;      // the select register has eight outputs
constexpr int kMaxBoards = 8;
constexpr int kMaxWidth = kModuleWidth * kMaxPanels;
constexpr size_t kMaxFrameBytes = (size_t) kMaxWidth * kModuleHeight / 8;

constexpr size_t bytesFor(int width) { return (size_t) width * kModuleHeight / 8; }

// running configuration, written once by setup() at boot
inline bool rs485_ = false;
inline int panels_ = 4;
inline int boards_ = 1;
inline int address_ = 1;
inline char hostname_[32] = "flipdot-km";

// The saved configuration, applied by setup() at boot.
inline bool isRs485(const Settings& s) { return strcasecmp(s.topology, "rs485") == 0; }

// Copies the running configuration out of `s`.  Call once, before anything
// asks for sizes.
inline void setup(const Settings& s) {
    rs485_ = isRs485(s);
    panels_ = rs485_ ? 1 : s.panels;
    boards_ = rs485_ ? s.chain_count : 1;
    address_ = rs485_ ? s.chain_addr : 1;
    strncpy(hostname_, s.hostname, sizeof(hostname_) - 1);
    hostname_[sizeof(hostname_) - 1] = 0;
}

// Hostname the board was started with (mDNS, DHCP, access point).
inline const char* hostname() { return hostname_; }

// True if the saved settings describe a different display or hostname than
// the one running, i.e. the board has to be rebooted to apply them.
inline bool rebootNeeded(const Settings& s) {
    return isRs485(s) != rs485_ || (isRs485(s) ? 1 : s.panels) != panels_ ||
           (isRs485(s) ? s.chain_count : 1) != boards_ ||
           (isRs485(s) ? s.chain_addr : 1) != address_ || strcasecmp(s.hostname, hostname_) != 0;
}

// Modules addressed by this board.
inline int panelsPerBoard() { return panels_; }
// Boards that make up the virtual display.
inline int boards() { return boards_; }
// Position of this board, 1 = leftmost.
inline int address() { return address_; }

inline int boardWidth() { return kModuleWidth * panels_; }
inline size_t boardBytes() { return bytesFor(boardWidth()); }
inline int width() { return boardWidth() * boards_; }
inline size_t frameBytes() { return bytesFor(width()); }

// The master renders the virtual display, a slave only shows its slice.
inline bool master() { return !rs485_ || address_ == 1; }
inline bool slave() { return rs485_ && address_ != 1; }

inline int panelsTotal() { return panels_ * boards_; }

}  // namespace fd::layout
