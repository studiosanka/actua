#include "tmc2209_driver.h"

#include <Arduino.h>
#include <TMCStepper.h>
#include <new>

#include "../hal/board_pins.h"
#include "tmc2209_util.h"

namespace actua {

static constexpr float R_SENSE = 0.11f;   // BTT TMC2209 V1.2 and MKS V2.0 modules

alignas(TMC2209Stepper) static uint8_t g_driverMem[sizeof(TMC2209Stepper)];
static TMC2209Stepper* g_driver = nullptr;

static int probeAddress(uint8_t addr, uint8_t* version) {
    // TX and RX share the PDN_UART node: the chip's 8-byte reply to a read of IOIN (0x06) follows the 4 bytes
    // of our own request, which we hear as an echo.
    while (Serial1.available()) Serial1.read();
    uint8_t req[4] = {0x05, addr, 0x06, 0};
    req[3] = tmcCrc(req, 3);
    Serial1.write(req, 4);
    Serial1.flush();
    uint8_t buf[16];
    int n = 0;
    uint32_t t0 = millis();
    while (millis() - t0 < 15 && n < 16) {
        while (Serial1.available() && n < 16) buf[n++] = Serial1.read();
    }
    bool valid = n >= 12 && buf[n - 8] == 0x05 && buf[n - 7] == 0xFF;
    // Reply: sync 0x05, 0xFF, register, 4 data bytes (MSB first), CRC. IOIN bits 31..24 are the version (0x21).
    *version = valid ? buf[n - 5] : 0;
    return valid ? 1 : 0;
}

bool Tmc2209::begin() {
    online_ = false;
    pinMode(pins::MS1, OUTPUT);
    pinMode(pins::MS2, OUTPUT);
    digitalWrite(pins::MS1, LOW);   // UART address 0
    digitalWrite(pins::MS2, LOW);
    pinMode(pins::EN, OUTPUT);
    digitalWrite(pins::EN, HIGH);   // driver off
    Serial1.end();
    // Hand both pads to the GPIO matrix first. Straight after reset GPIO17 is still on its default UART0 RX pad
    // function, and Serial1.begin() on it then heard nothing until the pins had been through pinMode() once
    // (found on the bench).
    pinMode(pins::UART_RX, INPUT);
    pinMode(pins::UART_TX, INPUT);
    Serial1.begin(115200, SERIAL_8N1, pins::UART_RX, pins::UART_TX);
    delay(20);
    int found = -1;
    for (uint8_t a = 0; a < 4 && found < 0; ++a) {
        uint8_t ver = 0;
        if (probeAddress(a, &ver)) { found = a; version_ = ver; }
        delay(5);
    }
    if (found < 0) {
        Serial1.end();
        pinMode(pins::UART_TX, INPUT);
        pinMode(pins::UART_RX, INPUT);
        return false;
    }
    addr_ = (uint8_t)found;
    g_driver = new (g_driverMem) TMC2209Stepper(&Serial1, R_SENSE, addr_);
    g_driver->begin();
    delay(20);
    if (g_driver->test_connection() != 0) return false;
    g_driver->GSTAT(0b111);   // clear the power-up reset flag
    online_ = true;
    return true;
}

void Tmc2209::apply(uint16_t runMa, uint8_t holdPct, uint16_t microsteps, bool stealth) {
    if (!online_ || !g_driver) return;
    g_driver->pdn_disable(true);       // PDN_UART is the UART pin, not power-down
    g_driver->mstep_reg_select(true);  // microsteps from the register, not the MS pins
    g_driver->I_scale_analog(false);   // ignore the VREF pot; use the digital current below
    g_driver->toff(3);
    g_driver->blank_time(24);
    g_driver->rms_current(runMa, holdPct / 100.0f);
    g_driver->microsteps(microsteps);
    g_driver->intpol(true);
    g_driver->en_spreadCycle(!stealth);
    g_driver->pwm_autoscale(true);
}

bool Tmc2209::configIntact() {
    if (!online_ || !g_driver) return false;
    uint32_t g = g_driver->GCONF();
    return (g & (1UL << 6)) && (g & (1UL << 7)) && !(g & 1UL);   // pdn_disable, mstep_reg_select, !I_scale_analog
}

uint32_t Tmc2209::drvStatus() { return (online_ && g_driver) ? g_driver->DRV_STATUS() : 0; }

void Tmc2209::markOffline() { online_ = false; }

}  // namespace actua
