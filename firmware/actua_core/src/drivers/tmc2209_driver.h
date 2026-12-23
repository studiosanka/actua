// TMC2209 over its single-wire UART (TX through 1 k, RX direct, both on PDN_UART), using the TMCStepper library.
// The motor cannot be enabled unless the chip answers: there is no standalone mode.
#pragma once
#include <stdint.h>

namespace actua {

class Tmc2209 {
public:
    // Probes addresses 0..3, configures the chip. False if it does not answer.
    bool begin();
    bool online() const { return online_; }

    // Push settings to the chip (no-op when offline).
    void apply(uint16_t runMa, uint8_t holdPct, uint16_t microsteps, bool stealth);

    // True while the chip still holds the settings apply() wrote. A chip that lost VM forgets them.
    bool configIntact();

    uint32_t drvStatus();
    uint8_t version() const { return version_; }

    void markOffline();   // after the safety code has seen it fail

private:
    bool online_ = false;
    uint8_t version_ = 0, addr_ = 0;
};

}  // namespace actua
