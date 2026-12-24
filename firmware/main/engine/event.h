#pragma once

// What the interfaces hand to the display engine.  Events are queued and
// run by the engine task, so neither the transports nor the modes need locks.

#include <stdint.h>
#include <stddef.h>
#include <vector>

#include "frame.h"

namespace fd {

enum class Transport : uint8_t { Web = 0, Telnet, Legacy, Serial, Udp };

// Who issued an event.  `id` is unique per connection (0 for connectionless
// transports) so a mode can bind state to it, e.g. a joined pong paddle.
struct Session {
    int id = 0;
    Transport transport = Transport::Web;
};

struct Event {
    enum Type : uint8_t {
        SetMode,
        SetText,
        Pixel,          // a = x, b = y, c = 1/0
        CanvasAction,   // a = CanvasClear/CanvasFill/CanvasInvert/CanvasRandom
        Pen,            // a = 1 pen down, 0 up
        Move,           // move cursor by a, b
        CursorTo,       // a = x, b = y
        Mode,           // for one mode: a = its id, b names an action of that mode, c and d carry the arguments
        SessionEnd,     // a connection is gone; every mode sees it
        LegacyFrame,    // ptr = BitArray*, shown as the canvas (local slice)
        LegacyScroll,   // ptr = std::vector<uint16_t>*, shifts the canvas
        ExternalFrame,  // data = 224 bytes from the RS485 bus (slave role)
    };

    enum CanvasAction { CanvasClear = 0, CanvasFill, CanvasInvert, CanvasRandom };

    Type type;
    int a = 0;
    int b = 0;
    int c = 0;
    int d = 0;
    Session session;
    char* text = nullptr;       // owned, for SetText
    uint8_t* data = nullptr;    // owned, for ExternalFrame
    void* ptr = nullptr;        // owned, for LegacyFrame / LegacyScroll

    void destroy();
};

}  // namespace fd
