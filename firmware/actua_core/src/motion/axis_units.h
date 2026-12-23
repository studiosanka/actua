// Unit conversions for the stepper axis (output-shaft degrees <-> microsteps). No hardware.
#pragma once
#include <math.h>
#include <stdint.h>

namespace actua {

constexpr float FULL_STEPS_PER_REV = 200.0f;   // 1.8 degree motor

inline float stepsPerDeg(uint16_t microsteps, float gearRatio) {
    return FULL_STEPS_PER_REV * (float)microsteps * gearRatio / 360.0f;
}

// Rounds to the nearest microstep. False if the result does not fit comfortably in an int32.
inline bool degToSteps(float deg, float stepsPerDegree, int32_t* out) {
    double s = (double)deg * (double)stepsPerDegree;
    if (!(fabs(s) < 1.0e9)) return false;   // also rejects NaN
    *out = (int32_t)llround(s);
    return true;
}

inline float stepsToDeg(int32_t steps, float stepsPerDegree) { return (float)steps / stepsPerDegree; }

}  // namespace actua
