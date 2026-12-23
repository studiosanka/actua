// Logic of one servo / ESC output: mode, enable, arming and the pulse width. No hardware here (the LEDC side is
// in pwm_out.cpp), so the tests can run it on a PC. Time is passed in, never read.
//
// Both servo and ESC use the same signal: a 1 to 2.5 ms pulse repeated at 50 Hz (up to 400 Hz for ESCs that
// accept it). Servo: the pulse width is the angle. ESC: the pulse width is the throttle.
//
// Safety rules built in:
//  - outputs are off at boot and only start on an explicit enable;
//  - an ESC output starts at its idle pulse (minimum throttle, or centre for a bidirectional ESC) and ignores
//    the throttle for `armMs` (most ESCs need to see idle for a second or two before they accept throttle);
//  - throttle set during that window is discarded, so it cannot start the motor the moment arming ends;
//  - a fault cut forces the ESC throttle to zero and keeps it there until the cut is cleared.
#pragma once
#include <stdint.h>

namespace actua {

enum class OutMode : uint8_t { Off = 0, Servo = 1, Esc = 2, EscBidir = 3 };

struct PwmConfig {
    uint16_t servoMinUs = 500, servoMaxUs = 2500;   // 0 and 180 degrees
    uint16_t escMinUs = 1000, escMaxUs = 2000;      // idle/full throttle (bidirectional: full reverse/forward)
    uint16_t armMs = 2000;
};

class PwmChannel {
public:
    OutMode mode() const { return mode_; }
    bool enabled() const { return enabled_; }

    // Changing the mode always switches the output off first, so a servo setting can never become an ESC
    // throttle by accident.
    void setMode(OutMode m) {
        if (m != mode_) disable();
        mode_ = m;
    }

    bool enable(uint32_t nowMs, const PwmConfig& c) {
        if (mode_ == OutMode::Off) return false;
        if (enabled_) return true;
        enabled_ = true;
        throttle_ = 0;
        armUntil_ = nowMs + (isEsc() ? c.armMs : 0);
        return true;
    }
    void disable() {
        enabled_ = false;
        throttle_ = 0;
    }

    void setAngle(float deg) { angle_ = deg < 0 ? 0 : (deg > 180 ? 180 : deg); }
    float angle() const { return angle_; }

    // Returns the throttle that will actually be applied (0 while arming, cut, or not an ESC).
    float setThrottle(float pct, uint32_t nowMs) {
        float lo = mode_ == OutMode::EscBidir ? -100.0f : 0.0f;
        if (pct < lo) pct = lo;
        if (pct > 100.0f) pct = 100.0f;
        throttle_ = (isEsc() && enabled_ && armed(nowMs) && !cut_) ? pct : 0.0f;
        return throttle_;
    }
    float throttle() const { return throttle_; }

    bool armed(uint32_t nowMs) const { return enabled_ && isEsc() && (int32_t)(nowMs - armUntil_) >= 0; }

    // Force the throttle to zero now, and keep it there until released.
    void setFaultCut(bool cut) {
        cut_ = cut;
        if (cut) throttle_ = 0;
    }
    bool cut() const { return cut_; }

    // Pulse width in microseconds, 0 = no pulse (output off).
    uint16_t pulseUs(const PwmConfig& c) const {
        if (!enabled_) return 0;
        switch (mode_) {
            case OutMode::Servo:
                return (uint16_t)(c.servoMinUs + (c.servoMaxUs - c.servoMinUs) * (angle_ / 180.0f) + 0.5f);
            case OutMode::Esc:
                return (uint16_t)(c.escMinUs + (c.escMaxUs - c.escMinUs) * (throttle_ / 100.0f) + 0.5f);
            case OutMode::EscBidir: {
                float centre = (c.escMinUs + c.escMaxUs) / 2.0f;
                return (uint16_t)(centre + (c.escMaxUs - c.escMinUs) / 2.0f * (throttle_ / 100.0f) + 0.5f);
            }
            default: return 0;
        }
    }

private:
    bool isEsc() const { return mode_ == OutMode::Esc || mode_ == OutMode::EscBidir; }
    OutMode mode_ = OutMode::Off;
    bool enabled_ = false, cut_ = false;
    float angle_ = 90.0f, throttle_ = 0.0f;
    uint32_t armUntil_ = 0;
};

}  // namespace actua
