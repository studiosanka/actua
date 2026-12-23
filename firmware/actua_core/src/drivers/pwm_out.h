// Hardware side of the servo / ESC outputs: drives the three signal pins with the LEDC peripheral.
// The decision of what pulse to send is PwmChannel's (pwm_channel.h).
#pragma once
#include <stdint.h>

namespace actua {

// Make the pin send `pulseUs` microseconds every period (freqHz), or go quiet and low when pulseUs is 0.
// Safe to call every loop with the same values.
void pwmWrite(uint8_t pin, uint16_t pulseUs, uint16_t freqHz);

}  // namespace actua
