#include "pwm_out.h"

#include <Arduino.h>

namespace actua {

namespace {
struct Slot { uint8_t pin; uint16_t freq; bool on; };
Slot g_slots[8];
}  // namespace

static Slot* slotFor(uint8_t pin) {
    for (auto& s : g_slots) if (s.pin == pin && (s.on || s.freq)) return &s;
    for (auto& s : g_slots) if (!s.on && !s.freq) { s.pin = pin; return &s; }
    return nullptr;
}

void pwmWrite(uint8_t pin, uint16_t pulseUs, uint16_t freqHz) {
    Slot* s = slotFor(pin);
    if (!s) return;
    if (pulseUs == 0 || freqHz == 0) {
        if (s->on) {
            ledcDetach(pin);
            s->on = false;
        }
        pinMode(pin, OUTPUT);
        digitalWrite(pin, LOW);   // no pulses: a servo goes limp, an ESC sees no signal
        return;
    }
    if (s->on && s->freq != freqHz) {   // frequency changed: re-attach
        ledcDetach(pin);
        s->on = false;
    }
    if (!s->on) {
        if (!ledcAttach(pin, freqHz, 16)) return;
        s->on = true;
        s->freq = freqHz;
    }
    uint32_t periodUs = 1000000UL / freqHz;
    if (pulseUs >= periodUs) pulseUs = (uint16_t)(periodUs - 1);
    ledcWrite(pin, (uint32_t)pulseUs * 65535UL / periodUs);
}

}  // namespace actua
