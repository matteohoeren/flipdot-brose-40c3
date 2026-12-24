#pragma once

#include <time.h>

// Wall clock time through SNTP.  Needed for TLS (certificate dates) and for
// the schedule and clock modes.
namespace fd::clock {

void setup();                 // starts SNTP, call once networking is up
// Sets the zone local time is shown in, as a POSIX TZ string, e.g.
// "CET-1CEST,M3.5.0,M10.5.0/3".  Applies at once; call after setup() and
// whenever the setting changes.
void applyTimezone(const char* tz);
bool synced();                // true once we have a valid date
time_t bootWallClock();       // wall clock time of the boot (valid after sync)

}  // namespace fd::clock
