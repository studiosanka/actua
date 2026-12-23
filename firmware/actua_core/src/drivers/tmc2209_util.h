// TMC2209 helpers that need no hardware: datagram CRC and DRV_STATUS decoding.
#pragma once
#include <stdint.h>

namespace actua {

// TMC datagram CRC8 (polynomial 0x07, LSB first).
inline uint8_t tmcCrc(const uint8_t* d, uint8_t n) {
    uint8_t crc = 0;
    for (uint8_t i = 0; i < n; ++i) {
        uint8_t b = d[i];
        for (uint8_t k = 0; k < 8; ++k) {
            if ((crc >> 7) ^ (b & 1)) crc = (uint8_t)((crc << 1) ^ 0x07);
            else crc = (uint8_t)(crc << 1);
            b >>= 1;
        }
    }
    return crc;
}

// Flags in the tmc.status parameter.
constexpr uint8_t TMC_OTPW = 1, TMC_OT = 2, TMC_SHORT = 4, TMC_OPEN_LOAD = 8, TMC_STANDSTILL = 16;

inline uint8_t tmcStatusFlags(uint32_t drvStatus) {
    uint8_t f = 0;
    if (drvStatus & (1UL << 0)) f |= TMC_OTPW;
    if (drvStatus & (1UL << 1)) f |= TMC_OT;
    if (drvStatus & ((1UL << 2) | (1UL << 3) | (1UL << 4) | (1UL << 5))) f |= TMC_SHORT;   // s2ga, s2gb, s2vsa, s2vsb
    if (drvStatus & ((1UL << 6) | (1UL << 7))) f |= TMC_OPEN_LOAD;                         // ola, olb
    if (drvStatus & (1UL << 31)) f |= TMC_STANDSTILL;
    return f;
}

// Temperature level from DRV_STATUS: 0 below 120 C, 1 at least 120 C, 2 at least 143 C, 3 at least 150 C, 4 at least 157 C
// (bits t120, t143, t150, t157). The chip reports thresholds, not a measured temperature.
inline uint8_t tmcTempLevel(uint32_t drvStatus) {
    if (drvStatus & (1UL << 11)) return 4;
    if (drvStatus & (1UL << 10)) return 3;
    if (drvStatus & (1UL << 9)) return 2;
    if (drvStatus & (1UL << 8)) return 1;
    return 0;
}

// Largest valid microstep setting (1, 2, 4 ... 256) that does not exceed v.
inline uint16_t tmcValidMicrosteps(uint16_t v) {
    uint16_t m = 1;
    while ((uint32_t)m * 2 <= v && m < 256) m = (uint16_t)(m * 2);
    return m;
}

}  // namespace actua
