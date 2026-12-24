#pragma once

namespace fd::legacy {

// The original binary protocol on TCP port 3000 (see protocol/ and
// flipui/commands.py).  Several clients may be connected at once.
void start();

}  // namespace fd::legacy
