// Joint board v1.3 pin map. Source of truth: firmware/joint_node/src/modules/config/board_config.h.
#pragma once
#include <stdint.h>

namespace actua {
namespace pins {

constexpr uint8_t STEP = 0;
constexpr uint8_t DIR = 1;
constexpr uint8_t EN = 3;          // active low, pulled up on the board: the driver is off until firmware drives it low
constexpr uint8_t UART_TX = 5;     // through 1 k to PDN_UART
constexpr uint8_t UART_RX = 17;    // straight to PDN_UART
constexpr uint8_t MS1 = 15;        // both low = TMC2209 UART address 0
constexpr uint8_t MS2 = 16;
constexpr uint8_t SERVO[3] = {6, 7, 4};   // the three servo / ESC signal pins (1 k series resistor on the board)
constexpr uint8_t BOOT_BUTTON = 9; // the Super Mini's own button, used as an E-STOP

}  // namespace pins
}  // namespace actua
