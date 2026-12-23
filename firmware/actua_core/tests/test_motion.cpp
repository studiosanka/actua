// Host-side tests for the motion, PWM output and safety logic (no hardware).
#include <stdio.h>
#include <stdlib.h>

#include "../src/drivers/pwm_channel.h"
#include "../src/drivers/tmc2209_util.h"
#include "../src/motion/axis_units.h"
#include "../src/motion/step_gen.h"
#include "../src/safety/safety.h"

using namespace actua;

static int g_fail = 0, g_checks = 0;
#define CHECK(c)                                                  \
    do {                                                          \
        g_checks++;                                               \
        if (!(c)) {                                               \
            g_fail++;                                             \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c);   \
        }                                                         \
    } while (0)

// Runs the generator tick by tick (one tick = 20 us). Returns the ticks used, or -1 if it never went idle.
struct Run { long ticks; long pulses; int32_t maxPos, minPos; float peakSps; int dirChanges; };
static Run runUntilIdle(StepGen& g, long maxTicks) {
    Run r{0, 0, g.position(), g.position(), 0, 0};
    int lastDir = g.dir;
    for (long t = 0; t < maxTicks; t++) {
        if (g.tick()) r.pulses++;
        int32_t p = g.position();
        if (p > r.maxPos) r.maxPos = p;
        if (p < r.minPos) r.minPos = p;
        float v = fabsf(g.speedStepsPerSec());
        if (v > r.peakSps) r.peakSps = v;
        if (g.dir != lastDir) { r.dirChanges++; lastDir = g.dir; }
        if (!g.running()) { r.ticks = t; return r; }
    }
    r.ticks = -1;
    return r;
}

static void testStepGen() {
    {   // a long move reaches the target exactly, never overshoots, and respects the speed limit
        StepGen g;
        g.setSpeed(4000);
        g.setAccel(8000);
        g.moveTo(10000);
        Run r = runUntilIdle(g, 5000000);
        CHECK(r.ticks > 0);
        CHECK(g.position() == 10000);
        CHECK(r.maxPos == 10000);                       // no overshoot
        CHECK(r.pulses == 10000);                       // every step sent exactly once
        CHECK(r.peakSps <= 4000 * 1.02f && r.peakSps >= 4000 * 0.95f);
        // trapezoid time: 10000 steps, ramps of 0.5 s each cover 1000 steps -> 2 + 8000/4000 s... about 3 s
        double secs = r.ticks * 20e-6;
        CHECK(secs > 2.7 && secs < 3.6);
    }
    {   // a short move never reaches full speed (triangular profile) and still ends exactly on target
        StepGen g;
        g.setSpeed(4000);
        g.setAccel(8000);
        g.moveTo(300);
        Run r = runUntilIdle(g, 5000000);
        CHECK(r.ticks > 0 && g.position() == 300 && r.maxPos == 300);
        CHECK(r.peakSps < 4000);
    }
    {   // negative move
        StepGen g;
        g.setSpeed(3000);
        g.setAccel(6000);
        g.moveTo(-2500);
        Run r = runUntilIdle(g, 5000000);
        CHECK(g.position() == -2500 && r.minPos == -2500 && r.maxPos == 0);
    }
    {   // retargeting behind the motor mid-move brakes, then reverses (never flips direction at speed)
        StepGen g;
        g.setSpeed(5000);
        g.setAccel(10000);
        g.moveTo(20000);
        for (long t = 0; t < 40000; t++) g.tick();      // 0.8 s in: moving fast
        CHECK(g.speedStepsPerSec() > 1000);
        g.moveTo(0);
        Run r = runUntilIdle(g, 6000000);
        CHECK(r.ticks > 0 && g.position() == 0);
        CHECK(r.dirChanges == 1);
    }
    {   // stop() decelerates to a standstill; the position stays where it stopped
        StepGen g;
        g.setSpeed(4000);
        g.setAccel(8000);
        g.run(1);
        for (long t = 0; t < 100000; t++) g.tick();
        g.stop();
        Run r = runUntilIdle(g, 2000000);
        CHECK(r.ticks > 0 && !g.running());
        CHECK(g.position() > 0);
        CHECK(r.ticks * 20e-6 < 0.8);                    // 4000 steps/s at 8000 steps/s^2 stops in ~0.5 s
    }
    {   // forceStop is immediate
        StepGen g;
        g.setSpeed(4000);
        g.setAccel(8000);
        g.moveTo(100000);
        for (long t = 0; t < 20000; t++) g.tick();
        g.forceStop();
        CHECK(!g.running());
        int32_t p = g.position();
        for (long t = 0; t < 2000; t++) CHECK(!g.tick());
        CHECK(g.position() == p);
    }
    {   // speed is clamped to what the 20 us tick can do
        StepGen g;
        float hz = g.setSpeed(1e9f);
        CHECK(hz == (float)StepGen::MAX_STEP_HZ);
    }
}

static void testPwm() {
    PwmConfig c;
    PwmChannel ch;
    CHECK(ch.mode() == OutMode::Off && !ch.enabled() && ch.pulseUs(c) == 0);
    CHECK(!ch.enable(0, c));                              // off mode cannot be enabled

    ch.setMode(OutMode::Servo);
    CHECK(ch.pulseUs(c) == 0);                            // still no pulse until enabled
    CHECK(ch.enable(1000, c));
    ch.setAngle(0);   CHECK(ch.pulseUs(c) == 500);
    ch.setAngle(90);  CHECK(ch.pulseUs(c) == 1500);
    ch.setAngle(180); CHECK(ch.pulseUs(c) == 2500);
    ch.setAngle(400); CHECK(ch.pulseUs(c) == 2500);       // clamped
    ch.setAngle(-5);  CHECK(ch.pulseUs(c) == 500);
    CHECK(ch.setThrottle(50, 5000) == 0);                 // a servo ignores throttle
    ch.setMode(OutMode::Esc);                             // mode change switches the output off
    CHECK(!ch.enabled() && ch.pulseUs(c) == 0);

    // ESC: idle pulse, arming window, throttle mapping
    CHECK(ch.enable(10000, c));
    CHECK(ch.pulseUs(c) == 1000);                         // idle
    CHECK(!ch.armed(10500));
    CHECK(ch.setThrottle(60, 10500) == 0);                // ignored while arming
    CHECK(ch.pulseUs(c) == 1000);
    CHECK(ch.armed(12000));
    CHECK(ch.throttle() == 0);                            // the early request did not carry over
    CHECK(ch.setThrottle(50, 12000) == 50 && ch.pulseUs(c) == 1500);
    CHECK(ch.setThrottle(100, 12001) == 100 && ch.pulseUs(c) == 2000);
    CHECK(ch.setThrottle(250, 12002) == 100);             // clamped
    CHECK(ch.setThrottle(-30, 12003) == 0 && ch.pulseUs(c) == 1000);   // unidirectional: no reverse
    // fault cut forces zero and holds it
    ch.setThrottle(40, 12004);
    ch.setFaultCut(true);
    CHECK(ch.throttle() == 0 && ch.pulseUs(c) == 1000);
    CHECK(ch.setThrottle(40, 12005) == 0);
    ch.setFaultCut(false);
    CHECK(ch.setThrottle(40, 12006) == 40);
    ch.disable();
    CHECK(ch.pulseUs(c) == 0 && ch.throttle() == 0);

    // bidirectional ESC: centre is neutral
    ch.setMode(OutMode::EscBidir);
    CHECK(ch.enable(20000, c));
    CHECK(ch.pulseUs(c) == 1500);
    CHECK(ch.setThrottle(100, 22000) == 100 && ch.pulseUs(c) == 2000);
    CHECK(ch.setThrottle(-100, 22001) == -100 && ch.pulseUs(c) == 1000);
    CHECK(ch.setThrottle(-50, 22002) == -50 && ch.pulseUs(c) == 1250);

    // arming time survives the millis() wrap
    PwmChannel w;
    w.setMode(OutMode::Esc);
    w.enable(0xFFFFFF00u, c);
    CHECK(!w.armed(0xFFFFFF10u));
    CHECK(w.armed(0xFFFFFF00u + 2000u));
}

static void testSafety() {
    FaultLatch f;
    CHECK(!f.active());
    f.set(Fault::CommsTimeout);
    f.set(Fault::EstopButton);                            // the first cause is kept
    CHECK(f.code() == Fault::CommsTimeout);
    f.clear();
    CHECK(!f.active());
    CHECK(!hostTimedOut(5000, 4000, 3000));
    CHECK(hostTimedOut(7100, 4000, 3000));
    CHECK(!hostTimedOut(99999, 0, 0));                    // 0 = off
    CHECK(!hostTimedOut(100, 0xFFFFFF00u, 3000));         // wrap: only 356 ms passed
}

static void testTmcAndUnits() {
    // CRC8 of a read request, checked against the value the TMC2209 datasheet gives for 05 00 00 -> 0x48
    uint8_t req[3] = {0x05, 0x00, 0x00};
    CHECK(tmcCrc(req, 3) == 0x48);
    CHECK(tmcStatusFlags(0) == 0);
    CHECK(tmcStatusFlags(1) == TMC_OTPW);
    CHECK(tmcStatusFlags((1UL << 1) | (1UL << 31)) == (TMC_OT | TMC_STANDSTILL));
    CHECK(tmcStatusFlags(1UL << 3) == TMC_SHORT && tmcStatusFlags(1UL << 7) == TMC_OPEN_LOAD);
    CHECK(tmcTempLevel(0) == 0 && tmcTempLevel(1UL << 8) == 1 && tmcTempLevel(1UL << 9) == 2 &&
          tmcTempLevel(1UL << 10) == 3 && tmcTempLevel((1UL << 11) | (1UL << 8)) == 4);
    CHECK(tmcValidMicrosteps(1) == 1 && tmcValidMicrosteps(7) == 4 && tmcValidMicrosteps(16) == 16 &&
          tmcValidMicrosteps(255) == 128 && tmcValidMicrosteps(256) == 256 && tmcValidMicrosteps(0) == 1);

    float spd = stepsPerDeg(16, 25.0f);                   // 200 * 16 * 25 / 360
    CHECK(fabsf(spd - 222.2222f) < 0.01f);
    int32_t s;
    CHECK(degToSteps(90.0f, spd, &s) && s == 20000);
    CHECK(degToSteps(-0.001f, spd, &s) && s == 0);
    CHECK(!degToSteps(1e9f, spd, &s));
    CHECK(!degToSteps(NAN, spd, &s));
    CHECK(fabsf(stepsToDeg(20000, spd) - 90.0f) < 1e-3f);
}

int main() {
    testStepGen();
    testPwm();
    testSafety();
    testTmcAndUnits();
    printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
