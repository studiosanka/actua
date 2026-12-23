// Fault latch and host heartbeat check. Pure logic, no hardware.
#pragma once
#include <stdint.h>

namespace actua {

enum class Fault : uint8_t {
    None = 0,
    EstopButton = 1,     // BOOT button pressed
    CommsTimeout = 2,    // the host stopped talking while something was enabled
    DriverLost = 3,      // the TMC2209 stopped answering on UART
    DriverOvertemp = 4,  // driver at its over-temperature limit
    DriverShort = 5,     // driver reports a short
    EstopCommand = 6,    // estop command from the host
};

// Keeps the first fault until it is cleared, so the cause is not overwritten by the faults it triggers.
class FaultLatch {
public:
    void set(Fault f) {
        if (code_ == Fault::None) code_ = f;
    }
    void clear() { code_ = Fault::None; }
    Fault code() const { return code_; }
    bool active() const { return code_ != Fault::None; }

private:
    Fault code_ = Fault::None;
};

// timeoutMs 0 turns the check off. lastActivityMs is when the last command from the host arrived.
inline bool hostTimedOut(uint32_t nowMs, uint32_t lastActivityMs, uint32_t timeoutMs) {
    return timeoutMs != 0 && (uint32_t)(nowMs - lastActivityMs) > timeoutMs;
}

}  // namespace actua
