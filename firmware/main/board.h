// Pin map of the flipdot-brose board.  Everything here comes from
// pcb/flipdot-brose.kicad_pcb, U3 (ESP32-WROOM-32E-N4).  Keep the two in
// sync, a wrong pin here means the panel does not light up or, worse, the
// driver outputs stay enabled.
#pragma once

#include <driver/gpio.h>
#include <driver/uart.h>

namespace fd::board {

// flip-dot driver (74HC595 shift registers, TBD62083 / TBD62783 drivers)
constexpr gpio_num_t kSrSer      = GPIO_NUM_17;  // shift register data
constexpr gpio_num_t kSrClk      = GPIO_NUM_18;  // shift register clock
constexpr gpio_num_t kSrClr      = GPIO_NUM_13;  // shift register clear (low active)
constexpr gpio_num_t kRclkSel    = GPIO_NUM_16;  // latch: panel select
constexpr gpio_num_t kRclkConf   = GPIO_NUM_19;  // latch: row/column configuration
constexpr gpio_num_t kOeSel      = GPIO_NUM_4;   // output enable: panel drivers (low active)
constexpr gpio_num_t kOeConf     = GPIO_NUM_15;  // output enable: configuration (high active)

// Addressable backlight / ambient LEDs (count and chip type are settings)
constexpr gpio_num_t kLedData    = GPIO_NUM_25;
constexpr int kLedDefaultCount   = 36;

// RS485 (SP3485), used to chain several boards
constexpr uart_port_t kRs485Uart         = UART_NUM_1;   // UART1
constexpr gpio_num_t kRs485Tx    = GPIO_NUM_22;
constexpr gpio_num_t kRs485Rx    = GPIO_NUM_23;
constexpr gpio_num_t kRs485De    = GPIO_NUM_21;  // driven by the UART RTS line

// Panels: Brose modules of 28 x 16 dots on the panel bus.  How many this
// board drives is a setting, see layout.h.
constexpr int kModuleWidth       = 28;
constexpr int kModuleHeight      = 16;

}  // namespace fd::board
