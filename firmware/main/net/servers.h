#pragma once

namespace fd::servers {

// Line based services: telnet (23), UDP text commands (3333) and the USB
// serial console.  `startUart` skips the console (e.g. before the UART is up).
void start(bool withConsole);

}  // namespace fd::servers
