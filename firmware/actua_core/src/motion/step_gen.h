// Timer-driven trapezoidal step generator for the ESP32-C6 (no FPU, 32-bit RISC-V).
// Ported from the joint bench test generator, which ran on the C6. Notes from there:
//  - the tick is 20 us (max step rate ~25 kHz) so the ISR always has plenty of cycles;
//  - velocity is changed every UPD ticks, not every tick, so the acceleration step is large enough to be
//    accurate at low accelerations;
//  - no 64-bit division and no floating point in the ISR (libgcc helpers live in flash and must not be
//    called from an interrupt): the "must I brake now?" test is one 32x32->64 multiplication.
//
// Velocity is Q32 steps per tick. A 32-bit phase accumulator overflows once per step.
//
// Thread model: setters/getters run in loop() and take a critical section; tick() runs in the timer ISR on
// the same core, so the critical section masks it.
//
// The class compiles on a PC too (the critical section and IRAM attribute become no-ops), so the tests can
// run tick() in a loop and check the motion profile without hardware.
#pragma once
#include <stdint.h>

#ifdef ARDUINO
#include <Arduino.h>
#define SG_IRAM IRAM_ATTR
#define SG_LOCK() portENTER_CRITICAL(&mux_)
#define SG_UNLOCK() portEXIT_CRITICAL(&mux_)
#define SG_MUX_DECL portMUX_TYPE mux_ = portMUX_INITIALIZER_UNLOCKED;
#else
#include <math.h>
#define SG_IRAM
#define SG_LOCK()
#define SG_UNLOCK()
#define SG_MUX_DECL
#endif

namespace actua {

class StepGen {
 public:
  static constexpr uint32_t TICK_US = 20;             // 50 kHz tick -> up to ~25 kHz step rate
  static constexpr uint32_t TICK_HZ = 1000000u / TICK_US;
  static constexpr uint32_t MAX_STEP_HZ = TICK_HZ / 2 - 1;
  static constexpr uint8_t DIR_SETUP_TICKS = 2;       // DIR change -> first STEP (40 us; TMC2209 needs 20 ns)
  static constexpr uint32_t UPD = 8;                  // velocity updated every UPD ticks (160 us)
  enum Mode : uint8_t { IDLE = 0, GOTO, RUN, STOPPING };

  // Set by tick(); the ISR wrapper writes the DIR pin when dirDirty is set, before the pulse.
  volatile bool dirDirty = false;
  volatile int8_t dir = 1;                             // +1 / -1

  // ---------------------------------------------------------------- main loop API
  // Returns the speed actually applied (clamped to MAX_STEP_HZ).
  float setSpeed(float stepsPerSec) {
    if (stepsPerSec > MAX_STEP_HZ) stepsPerSec = MAX_STEP_HZ;
    if (stepsPerSec < 1) stepsPerSec = 1;
    uint32_t q = (uint32_t)((double)stepsPerSec / TICK_HZ * 4294967296.0);
    SG_LOCK();
    vmax_ = q;
    SG_UNLOCK();
    return stepsPerSec;
  }
  void setAccel(float stepsPerSec2) {
    if (stepsPerSec2 < 1) stepsPerSec2 = 1;
    // Velocity step per update (Q32 steps/tick): a * (UPD ticks) * (1 tick) in steps/tick.
    double q = (double)stepsPerSec2 * UPD / TICK_HZ / TICK_HZ * 4294967296.0;
    if (q < 1) q = 1;
    if (q > 1e9) q = 1e9;
    // creep speed: what a stepper reaches after its first step, sqrt(2a) steps/s
    double vmin = __builtin_sqrt(2.0 * (double)stepsPerSec2) / TICK_HZ * 4294967296.0;
    if (vmin < 1) vmin = 1;
    SG_LOCK();
    acc_ = (uint32_t)q;
    vmin_ = (uint32_t)vmin;
    SG_UNLOCK();
  }
  void moveTo(int32_t t) {
    SG_LOCK();
    target_ = t;
    latched_ = false;
    mode_ = GOTO;
    SG_UNLOCK();
  }
  // Relative to the current target while a move is running (so repeated commands add up),
  // otherwise relative to the current position.
  void move(int32_t d) {
    SG_LOCK();
    int32_t base = (mode_ == GOTO) ? target_ : pos_;
    target_ = base + d;
    latched_ = false;
    mode_ = GOTO;
    SG_UNLOCK();
  }
  void run(int8_t d) {
    SG_LOCK();
    runDir_ = d > 0 ? 1 : -1;
    latched_ = false;
    mode_ = RUN;
    SG_UNLOCK();
  }
  void stop() {                                        // decelerate to a stop
    SG_LOCK();
    if (mode_ != IDLE) mode_ = STOPPING;
    SG_UNLOCK();
  }
  void forceStop() {                                   // stop right now
    SG_LOCK();
    vel_ = 0;
    phase_ = 0;
    setup_ = 0;
    latched_ = false;
    mode_ = IDLE;
    target_ = pos_;
    SG_UNLOCK();
  }
  void setPosition(int32_t p) {
    SG_LOCK();
    pos_ = p;
    target_ = p;
    SG_UNLOCK();
  }
  int32_t position() {
    SG_LOCK();
    int32_t p = pos_;
    SG_UNLOCK();
    return p;
  }
  int32_t target() {
    SG_LOCK();
    int32_t t = target_;
    SG_UNLOCK();
    return t;
  }
  bool running() { return mode_ != IDLE; }
  float speedStepsPerSec() {                           // signed: negative while moving in the - direction
    SG_LOCK();
    uint32_t v = vel_;
    int8_t d = dir;
    SG_UNLOCK();
    float s = (float)((double)v / 4294967296.0 * TICK_HZ);
    return d < 0 ? -s : s;
  }

  // ------------------------------------------------------------------ ISR
  // Returns true if a STEP pulse must be started on this tick.
  bool SG_IRAM tick() {
    if (mode_ == IDLE) return false;

    int32_t rem = target_ - pos_;
    int8_t want = 0;
    if (mode_ == RUN) want = runDir_;
    else if (mode_ == GOTO) want = rem > 0 ? 1 : (rem < 0 ? -1 : 0);

    if (mode_ == GOTO && rem == 0) {                   // arrived (creep speed, so an abrupt stop is fine)
      vel_ = 0;
      phase_ = 0;
      latched_ = false;
      mode_ = IDLE;
      return false;
    }
    if (vel_ == 0) {
      latched_ = false;
      if (mode_ == STOPPING) {
        mode_ = IDLE;
        return false;
      }
      if (want != 0 && want != dir) {                  // reverse only from standstill
        dir = want;
        dirDirty = true;
        setup_ = DIR_SETUP_TICKS;
        return false;
      }
    }
    if (setup_) {
      --setup_;
      return false;
    }

    if (++updCount_ >= UPD) {
      updCount_ = 0;
      bool decel = false;
      bool toZero = false;                             // brake all the way to standstill
      if (mode_ == STOPPING || (mode_ == RUN && want != dir && vel_ > 0)) {
        decel = toZero = true;
      } else if (mode_ == GOTO && vel_ > 0 && want != dir) {   // target is behind us: brake, then reverse
        decel = toZero = true;
      } else if (mode_ == GOTO && vel_ > 0) {
        if (latched_) {
          decel = true;
        } else if (brakeNow(rem < 0 ? (uint32_t)(-rem) : (uint32_t)rem)) {
          decel = true;
          latched_ = true;
        }
      }

      if (decel) {
        uint32_t floor_ = toZero ? 0 : vmin_;          // keep creeping until the target is reached
        vel_ = vel_ > acc_ + floor_ ? vel_ - acc_ : floor_;
        if (vel_ > vmax_) vel_ = vmax_;
      } else if (vel_ < vmax_) {
        uint32_t n = vel_ < vmin_ ? vmin_ : vel_ + acc_;
        vel_ = (n >= vel_ && n < vmax_) ? n : vmax_;
      } else if (vel_ > vmax_) {                       // speed was lowered while running
        vel_ = (vel_ - vmax_ > acc_) ? vel_ - acc_ : vmax_;
      }
    }
    if (vel_ == 0) return false;

    uint32_t p = phase_ + vel_;
    bool step = p < phase_;                            // overflow = one step
    phase_ = p;
    if (step) pos_ = pos_ + dir;
    return step;
  }

 private:
  // True when `remaining` steps are no more than the braking distance plus a safety margin.
  // Braking distance = v^2 / (2 a). With v in Q32 steps/tick and the acceleration applied as acc_ every
  // UPD ticks (a = acc_ / (UPD * 2^32) steps/tick^2) this is  V^2 * UPD / (2 * acc_ * 2^32)  steps.
  // To avoid dividing, compare  remaining * 2 * acc_  with  ((V^2) >> 32) * UPD.
  // The margin covers the steps taken between two velocity updates (the test only runs once per update),
  // so the generator brakes a few steps early and creeps in, never late.
  bool SG_IRAM brakeNow(uint32_t remaining) const {
    uint32_t margin = (uint32_t)(((uint64_t)vel_ * UPD) >> 32) + 2;
    uint32_t r = remaining > margin ? remaining - margin : 0;
    uint64_t lhs = (uint64_t)r * (2u * acc_);
    uint64_t rhs = (((uint64_t)vel_ * vel_) >> 32) * UPD;
    return lhs <= rhs;
  }

  volatile int32_t pos_ = 0, target_ = 0;
  volatile Mode mode_ = IDLE;
  volatile int8_t runDir_ = 1;
  uint32_t vel_ = 0;                                   // Q32 steps per tick
  uint32_t vmax_ = 1u << 28;
  uint32_t vmin_ = 1u << 20;                           // creep speed, Q32 steps per tick
  uint32_t acc_ = 1u << 16;                            // Q32 steps/tick added per update (every UPD ticks)
  uint32_t phase_ = 0;
  uint8_t setup_ = 0;
  uint8_t updCount_ = 0;
  bool latched_ = false;
  SG_MUX_DECL
};

}  // namespace actua
