// Actua firmware, phase 4: stepper axis (TMC2209 over UART), three servo / ESC outputs, safety, on top of the core.
//
// SAFETY MODEL
//  - Everything is off at boot: the driver is disabled (EN high), every servo/ESC output sends no pulses.
//  - The motor only enables if the TMC2209 answers on UART and no fault is latched.
//  - A fault (BOOT button, estop command, host silent for safety.timeout_ms while something is active, driver lost,
//    driver over-temperature or short) stops the motor at once, disables the driver, forces every ESC throttle to
//    zero, and latches until the clear_fault command. Servos hold their last position.
//  - Any command from the host counts as the heartbeat, so a connected page that polls keeps the motor alive and
//    closing it stops the motor after the timeout.
#include <Arduino.h>
#include <esp_mac.h>
#include <soc/gpio_reg.h>

#include "../core/dispatcher.h"
#include "../core/registry.h"
#include "../core/router.h"
#include "../drivers/pwm_channel.h"
#include "../drivers/pwm_out.h"
#include "../drivers/tmc2209_driver.h"
#include "../drivers/tmc2209_util.h"
#include "../hal/board_pins.h"
#include "../link/serial_transport.h"
#include "../motion/axis_units.h"
#include "../motion/step_gen.h"
#include "../safety/safety.h"
#include "nvs_kv.h"
#include "param_store.h"

using namespace actua;

static const char* FW_VERSION = "0.3.0";

// ------------------------------------------------------------------------------------------ ids
enum : uint16_t {
  P_NODE = 1, P_UPTIME = 2, P_CRC_ERR = 5, P_BAD_FRAMES = 6, P_HEAP = 7, P_CHIP_TEMP = 8,
  P_MOTOR_MA = 10, P_HOLD_PCT = 11, P_MICROSTEPS = 12, P_STEALTH = 13, P_TMC_ONLINE = 14, P_TMC_STATUS = 15, P_TMC_TEMP = 16,
  P_GEAR = 20, P_INVERT = 21, P_VMAX = 22, P_ACCEL = 23, P_POS = 24, P_TARGET = 25, P_SPEED = 26, P_MOVING = 27, P_ENABLED = 28,
  P_TIMEOUT = 30, P_FAULT = 31,
  P_OUT_FREQ = 40, P_SERVO_MIN = 41, P_SERVO_MAX = 42, P_ESC_MIN = 43, P_ESC_MAX = 44, P_ESC_ARM = 45,
  P_OUT_BASE = 50,   // channel i: P_OUT_BASE + 10*i + {0 mode, 1 angle, 2 throttle, 3 pulse, 4 state}
};
enum : uint16_t {
  C_REBOOT = 0x0100, C_FACTORY_RESET = 0x0101,
  C_ENABLE = 0x0110, C_MOVE_TO = 0x0111, C_MOVE_BY = 0x0112, C_STOP = 0x0113, C_ESTOP = 0x0114, C_SET_ZERO = 0x0115,
  C_CLEAR_FAULT = 0x0120, C_TMC_REINIT = 0x0121, C_OUT_ENABLE = 0x0130, C_STREAM = 0x0140,
};
constexpr int NUM_OUT = 3;

// ------------------------------------------------------------------------------------------ state
static uint8_t g_node = 1;
static uint32_t g_uptime_s = 0, g_crc_err = 0, g_bad_frames = 0, g_heap = 0;

static uint16_t g_motor_ma = 500;       // a low, safe first-power-up current; raise it in small steps
static uint8_t g_hold_pct = 30;
static uint16_t g_microsteps = 16;
static uint8_t g_stealth = 0;
static uint8_t g_tmc_online = 0, g_tmc_status = 0, g_tmc_temp = 0;
static float g_chip_temp = 0;
static uint8_t g_stream_hz = 0;        // telemetry stream rate, 0 = off (never on at boot)
static uint16_t g_stream_seq = 0;

static float g_gear = 1.0f;             // motor turns per output turn; read at boot, so the scale cannot change mid-run
static float g_gear_applied = 1.0f;
static uint8_t g_invert = 0;
static float g_vmax_dps = 90.0f, g_accel_dps2 = 360.0f;
static float g_pos_deg = 0, g_target_deg = 0, g_speed_dps = 0;
static uint8_t g_moving = 0, g_enabled = 0;
static uint16_t g_applied_microsteps = 16;

static uint16_t g_timeout_ms = 3000;
static uint8_t g_fault = 0;

static uint16_t g_out_freq = 50, g_servo_min = 500, g_servo_max = 2500, g_esc_min = 1000, g_esc_max = 2000, g_esc_arm = 2000;
struct ChanVars { uint8_t mode = 0; float angle = 90, throttle = 0; uint16_t pulse = 0; uint8_t state = 0; };
static ChanVars g_cv[NUM_OUT];
static PwmChannel g_ch[NUM_OUT];

static volatile uint32_t g_restart_at = 0;
static volatile bool g_motor_dirty = true, g_kin_dirty = true;
static uint32_t g_last_activity = 0, g_last_handled = 0;
static bool g_boot_down = false;

static Registry g_reg;
static Dispatcher g_disp(g_reg, 1, FW_VERSION);
static Router g_router(g_disp);
static SerialTransport g_usb(Serial);
static NvsKv g_nvs;
static ParamStore g_store(g_nvs);
static StepGen g_sg;
static Tmc2209 g_tmc;
static FaultLatch g_faults;
static hw_timer_t* g_timer = nullptr;

static PwmConfig pwmCfg() {
  PwmConfig c;
  c.servoMinUs = g_servo_min; c.servoMaxUs = g_servo_max; c.escMinUs = g_esc_min; c.escMaxUs = g_esc_max; c.armMs = g_esc_arm;
  return c;
}

// ------------------------------------------------------------------------------------------ step ISR
static inline void IRAM_ATTR writeDirPin() {
  bool high = (g_sg.dir > 0) != (g_invert != 0);
  if (high) REG_WRITE(GPIO_OUT_W1TS_REG, 1UL << pins::DIR);
  else REG_WRITE(GPIO_OUT_W1TC_REG, 1UL << pins::DIR);
}
static void IRAM_ATTR onStepTimer() {
  REG_WRITE(GPIO_OUT_W1TC_REG, 1UL << pins::STEP);   // end the previous pulse (one tick wide)
  bool step = g_sg.tick();
  if (g_sg.dirDirty) { writeDirPin(); g_sg.dirDirty = false; }
  if (step) REG_WRITE(GPIO_OUT_W1TS_REG, 1UL << pins::STEP);
}

// ------------------------------------------------------------------------------------------ motor helpers
static float spd() { return stepsPerDeg(g_applied_microsteps, g_gear_applied); }

static void applyKinematics() {
  g_sg.setSpeed(g_vmax_dps * spd());   // clamps to what the 20 us tick can do
  g_sg.setAccel(g_accel_dps2 * spd());
  g_kin_dirty = false;
}

static void motorDisable() {
  g_sg.forceStop();
  digitalWrite(pins::EN, HIGH);   // active low: high = driver off
  g_enabled = 0;
}

static bool motorEnable() {
  if (g_faults.active() || !g_tmc.online() || !g_tmc.configIntact()) return false;
  digitalWrite(pins::EN, LOW);
  g_enabled = 1;
  return true;
}

static void applyMotorSettings() {
  if (g_sg.running()) return;   // the step scale must not change under a move; retried every loop
  g_microsteps = tmcValidMicrosteps(g_microsteps);
  if (g_microsteps != g_applied_microsteps) {   // keep the shaft angle: rescale the step count
    int32_t p = g_sg.position();
    g_sg.setPosition((int32_t)((int64_t)p * g_microsteps / g_applied_microsteps));
    g_applied_microsteps = g_microsteps;
    g_kin_dirty = true;
  }
  g_tmc.apply(g_motor_ma, g_hold_pct, g_microsteps, g_stealth != 0);
  g_motor_dirty = false;
}

static void outputsAllOff() {
  for (int i = 0; i < NUM_OUT; i++) { g_ch[i].disable(); pwmWrite(pins::SERVO[i], 0, g_out_freq); }
}

// A fault stops everything dangerous and latches until clear_fault.
static void raiseFault(Fault f) {
  g_faults.set(f);
  g_fault = (uint8_t)g_faults.code();
  motorDisable();
  for (int i = 0; i < NUM_OUT; i++) { g_ch[i].setFaultCut(true); g_cv[i].throttle = 0; }
}

// ------------------------------------------------------------------------------------------ hooks and commands
static void onParamChange(const Param& p) {
  g_store.save(p);
  switch (p.id) {
    case P_NODE: g_disp.setNodeId(g_node); break;
    case P_MOTOR_MA: case P_HOLD_PCT: case P_STEALTH: g_motor_dirty = true; break;
    case P_MICROSTEPS: g_microsteps = tmcValidMicrosteps(g_microsteps); g_motor_dirty = true; break;
    case P_VMAX: case P_ACCEL: g_kin_dirty = true; break;
    default: break;
  }
  if (p.id >= P_OUT_BASE && p.id < P_OUT_BASE + 10 * NUM_OUT) {
    int i = (p.id - P_OUT_BASE) / 10, k = (p.id - P_OUT_BASE) % 10;
    if (k == 0) g_ch[i].setMode((OutMode)g_cv[i].mode);
    else if (k == 1) g_ch[i].setAngle(g_cv[i].angle);
    else if (k == 2) g_cv[i].throttle = g_ch[i].setThrottle(g_cv[i].throttle, millis());   // write back what applies
  }
}

static Status cmdReboot(const uint8_t*, uint8_t, uint8_t*, uint8_t*) { g_restart_at = millis() + 200; return Status::Ok; }
static Status cmdFactoryReset(const uint8_t*, uint8_t, uint8_t* reply, uint8_t* replyLen) {
  reply[0] = (uint8_t)g_store.eraseAll(g_reg);
  *replyLen = 1;
  g_restart_at = millis() + 200;
  return Status::Ok;
}
static Status cmdEnable(const uint8_t* a, uint8_t n, uint8_t*, uint8_t*) {
  if (n != 1) return Status::BadLength;
  if (!a[0]) { motorDisable(); return Status::Ok; }
  return motorEnable() ? Status::Ok : Status::CmdFailed;   // fails: driver offline, config lost or a fault is latched
}
static bool readF32(const uint8_t* a, uint8_t n, float* v) {
  if (n != 4) return false;
  memcpy(v, a, 4);
  return !isnan(*v);
}
static Status moveCmd(const uint8_t* a, uint8_t n, bool relative) {
  float deg;
  if (!readF32(a, n, &deg)) return Status::BadLength;
  if (!g_enabled) return Status::CmdFailed;
  if (g_kin_dirty) applyKinematics();
  int32_t steps;
  if (!degToSteps(deg, spd(), &steps)) return Status::OutOfRange;
  if (relative) g_sg.move(steps); else g_sg.moveTo(steps);
  return Status::Ok;
}
static Status cmdMoveTo(const uint8_t* a, uint8_t n, uint8_t*, uint8_t*) { return moveCmd(a, n, false); }
static Status cmdMoveBy(const uint8_t* a, uint8_t n, uint8_t*, uint8_t*) { return moveCmd(a, n, true); }
static Status cmdStop(const uint8_t*, uint8_t, uint8_t*, uint8_t*) { g_sg.stop(); return Status::Ok; }
static Status cmdEstop(const uint8_t*, uint8_t, uint8_t*, uint8_t*) { raiseFault(Fault::EstopCommand); return Status::Ok; }
static Status cmdSetZero(const uint8_t*, uint8_t, uint8_t*, uint8_t*) {
  if (g_sg.running()) return Status::CmdFailed;
  g_sg.setPosition(0);
  return Status::Ok;
}
static Status cmdClearFault(const uint8_t*, uint8_t, uint8_t*, uint8_t*) {
  g_faults.clear();
  g_fault = 0;
  for (int i = 0; i < NUM_OUT; i++) g_ch[i].setFaultCut(false);   // throttle stays at zero until set again
  return Status::Ok;
}
static Status cmdTmcReinit(const uint8_t*, uint8_t, uint8_t*, uint8_t*) {
  if (g_enabled) return Status::CmdFailed;
  g_motor_dirty = true;
  return g_tmc.begin() ? Status::Ok : Status::CmdFailed;
}
static Status cmdOutEnable(const uint8_t* a, uint8_t n, uint8_t*, uint8_t*) {
  if (n != 2) return Status::BadLength;
  if (a[0] < 1 || a[0] > NUM_OUT) return Status::OutOfRange;
  int i = a[0] - 1;
  if (!a[1]) { g_ch[i].disable(); g_cv[i].throttle = 0; return Status::Ok; }
  return g_ch[i].enable(millis(), pwmCfg()) ? Status::Ok : Status::CmdFailed;   // fails when the mode is off
}

// Telemetry stream: packets of type Stream, id 1, sent to the host at hz (1..50). Off at boot; the page turns it on.
// Payload (little endian, 23 bytes): u32 t_ms, f32 pos_deg, f32 target_deg, f32 speed_dps, u8 flags (bit0 moving,
// bit1 enabled, bit2 fault), u8 tmc temperature level, f32 chip temperature C, u8 tmc status flags.
static Status cmdStream(const uint8_t* a, uint8_t n, uint8_t*, uint8_t*) {
  if (n != 1) return Status::BadLength;
  if (a[0] > 50) return Status::OutOfRange;
  g_stream_hz = a[0];
  return Status::Ok;
}
static void sendStream(uint32_t now) {
  Packet p;
  p.type = Type::Stream;
  p.src = g_disp.nodeId();
  p.dst = ADDR_HOST;
  p.seq = g_stream_seq++;
  p.id = 1;
  float s = spd(), pos = stepsToDeg(g_sg.position(), s), tgt = stepsToDeg(g_sg.target(), s), v = g_sg.speedStepsPerSec() / s;
  uint8_t flags = (g_sg.running() ? 1 : 0) | (g_enabled ? 2 : 0) | (g_faults.active() ? 4 : 0);
  uint8_t* o = p.payload;
  memcpy(o, &now, 4); memcpy(o + 4, &pos, 4); memcpy(o + 8, &tgt, 4); memcpy(o + 12, &v, 4);
  o[16] = flags; o[17] = g_tmc_temp; memcpy(o + 18, &g_chip_temp, 4); o[22] = g_tmc_status;
  p.len = 23;
  g_router.send(p);
}

// ------------------------------------------------------------------------------------------ registration
static const char* const OUT_NAMES[NUM_OUT][5] = {
  {"out1.mode", "out1.angle_deg", "out1.throttle_pct", "out1.pulse_us", "out1.state"},
  {"out2.mode", "out2.angle_deg", "out2.throttle_pct", "out2.pulse_us", "out2.state"},
  {"out3.mode", "out3.angle_deg", "out3.throttle_pct", "out3.pulse_us", "out3.state"},
};
constexpr float U32MAX = 4294967295.0f;
constexpr uint8_t PL = PARAM_PERSIST | PARAM_LIVE, LV = PARAM_LIVE, RO = PARAM_READONLY;

static void addParams() {
  g_reg.addParam({P_NODE, "device.node_id", ValType::U8, 1, 254, "", PL, &g_node});
  g_reg.addParam({P_UPTIME, "device.uptime_s", ValType::U32, 0, U32MAX, "s", RO, &g_uptime_s});
  g_reg.addParam({P_HEAP, "device.free_heap", ValType::U32, 0, U32MAX, "B", RO, &g_heap});
  g_reg.addParam({P_CHIP_TEMP, "device.chip_temp_c", ValType::F32, -100, 200, "C", RO, &g_chip_temp});
  g_reg.addParam({P_CRC_ERR, "link.crc_errors", ValType::U32, 0, U32MAX, "", RO, &g_crc_err});
  g_reg.addParam({P_BAD_FRAMES, "link.bad_frames", ValType::U32, 0, U32MAX, "", RO, &g_bad_frames});

  g_reg.addParam({P_MOTOR_MA, "motor.current_ma", ValType::U16, 100, 1770, "mA", PL, &g_motor_ma});
  g_reg.addParam({P_HOLD_PCT, "motor.hold_pct", ValType::U8, 0, 100, "%", PL, &g_hold_pct});
  g_reg.addParam({P_MICROSTEPS, "motor.microsteps", ValType::U16, 1, 256, "", PL, &g_microsteps});
  g_reg.addParam({P_STEALTH, "motor.stealthchop", ValType::Bool, 0, 1, "", PL, &g_stealth});
  g_reg.addParam({P_TMC_ONLINE, "tmc.online", ValType::Bool, 0, 1, "", RO, &g_tmc_online});
  g_reg.addParam({P_TMC_STATUS, "tmc.status", ValType::U8, 0, 255, "flags", RO, &g_tmc_status});
  g_reg.addParam({P_TMC_TEMP, "tmc.temp_level", ValType::U8, 0, 4, "0 to 4", RO, &g_tmc_temp});

  g_reg.addParam({P_GEAR, "axis.gear_ratio", ValType::F32, 0.01f, 10000, "reboot", PARAM_PERSIST, &g_gear});
  g_reg.addParam({P_INVERT, "axis.invert_dir", ValType::Bool, 0, 1, "", PL, &g_invert});
  g_reg.addParam({P_VMAX, "axis.vmax_dps", ValType::F32, 0.1f, 3600, "deg/s", PL, &g_vmax_dps});
  g_reg.addParam({P_ACCEL, "axis.accel_dps2", ValType::F32, 1, 20000, "deg/s2", PL, &g_accel_dps2});
  g_reg.addParam({P_POS, "axis.pos_deg", ValType::F32, -1e9f, 1e9f, "deg", RO, &g_pos_deg});
  g_reg.addParam({P_TARGET, "axis.target_deg", ValType::F32, -1e9f, 1e9f, "deg", RO, &g_target_deg});
  g_reg.addParam({P_SPEED, "axis.speed_dps", ValType::F32, -1e9f, 1e9f, "deg/s", RO, &g_speed_dps});
  g_reg.addParam({P_MOVING, "axis.moving", ValType::Bool, 0, 1, "", RO, &g_moving});
  g_reg.addParam({P_ENABLED, "axis.enabled", ValType::Bool, 0, 1, "", RO, &g_enabled});

  g_reg.addParam({P_TIMEOUT, "safety.timeout_ms", ValType::U16, 0, 60000, "ms", PL, &g_timeout_ms});
  g_reg.addParam({P_FAULT, "safety.fault", ValType::U8, 0, 255, "", RO, &g_fault});

  g_reg.addParam({P_OUT_FREQ, "out.freq_hz", ValType::U16, 50, 400, "Hz", PL, &g_out_freq});
  g_reg.addParam({P_SERVO_MIN, "out.servo_min_us", ValType::U16, 300, 1500, "us", PL, &g_servo_min});
  g_reg.addParam({P_SERVO_MAX, "out.servo_max_us", ValType::U16, 1500, 3000, "us", PL, &g_servo_max});
  g_reg.addParam({P_ESC_MIN, "out.esc_min_us", ValType::U16, 800, 1500, "us", PL, &g_esc_min});
  g_reg.addParam({P_ESC_MAX, "out.esc_max_us", ValType::U16, 1500, 2200, "us", PL, &g_esc_max});
  g_reg.addParam({P_ESC_ARM, "out.esc_arm_ms", ValType::U16, 500, 10000, "ms", PL, &g_esc_arm});
  for (int i = 0; i < NUM_OUT; i++) {
    uint16_t b = P_OUT_BASE + 10 * i;
    g_reg.addParam({(uint16_t)(b + 0), OUT_NAMES[i][0], ValType::U8, 0, 3, "", PL, &g_cv[i].mode});
    g_reg.addParam({(uint16_t)(b + 1), OUT_NAMES[i][1], ValType::F32, 0, 180, "deg", LV, &g_cv[i].angle});
    g_reg.addParam({(uint16_t)(b + 2), OUT_NAMES[i][2], ValType::F32, -100, 100, "%", LV, &g_cv[i].throttle});
    g_reg.addParam({(uint16_t)(b + 3), OUT_NAMES[i][3], ValType::U16, 0, 3000, "us", RO, &g_cv[i].pulse});
    g_reg.addParam({(uint16_t)(b + 4), OUT_NAMES[i][4], ValType::U8, 0, 2, "", RO, &g_cv[i].state});
  }

  g_reg.addCommand({C_REBOOT, "reboot", "", cmdReboot});
  g_reg.addCommand({C_FACTORY_RESET, "factory_reset", "", cmdFactoryReset});
  g_reg.addCommand({C_ENABLE, "enable", "on:u8", cmdEnable});
  g_reg.addCommand({C_MOVE_TO, "move_to", "deg:f32", cmdMoveTo});
  g_reg.addCommand({C_MOVE_BY, "move_by", "deg:f32", cmdMoveBy});
  g_reg.addCommand({C_STOP, "stop", "", cmdStop});
  g_reg.addCommand({C_ESTOP, "estop", "", cmdEstop});
  g_reg.addCommand({C_SET_ZERO, "set_zero", "", cmdSetZero});
  g_reg.addCommand({C_CLEAR_FAULT, "clear_fault", "", cmdClearFault});
  g_reg.addCommand({C_TMC_REINIT, "tmc_reinit", "", cmdTmcReinit});
  g_reg.addCommand({C_OUT_ENABLE, "out_enable", "ch:u8,on:u8", cmdOutEnable});
  g_reg.addCommand({C_STREAM, "stream", "hz:u8", cmdStream});
}

// ------------------------------------------------------------------------------------------ setup / loop
void setup() {
  // Everything off before anything else.
  pinMode(pins::EN, OUTPUT);
  digitalWrite(pins::EN, HIGH);
  pinMode(pins::STEP, OUTPUT);
  digitalWrite(pins::STEP, LOW);
  pinMode(pins::DIR, OUTPUT);
  digitalWrite(pins::DIR, LOW);
  for (int i = 0; i < NUM_OUT; i++) { pinMode(pins::SERVO[i], OUTPUT); digitalWrite(pins::SERVO[i], LOW); }
  pinMode(pins::BOOT_BUTTON, INPUT_PULLUP);

#if defined(ARDUINO_USB_CDC_ON_BOOT)
  Serial.setTxTimeoutMs(0);  // never block when no host is reading the port
#endif
  Serial.begin(115200);

  // Default node id from the chip MAC (1..254, may collide: set it from the UI). NVS overrides it.
  uint8_t mac[6] = {};
  esp_efuse_mac_get_default(mac);
  g_node = (uint8_t)(1 + (mac[5] % 254));

  addParams();
  if (g_nvs.begin()) g_store.loadAll(g_reg);
  g_reg.setOnChange(onParamChange);   // after loading, so restoring does not write straight back
  g_disp.setNodeId(g_node);
  g_router.addTransport(&g_usb);

  g_microsteps = tmcValidMicrosteps(g_microsteps);
  g_applied_microsteps = g_microsteps;
  g_gear_applied = g_gear;
  for (int i = 0; i < NUM_OUT; i++) g_ch[i].setMode((OutMode)(g_cv[i].mode > 3 ? 0 : g_cv[i].mode));   // enabled only by out_enable

  g_tmc.begin();
  g_tmc_online = g_tmc.online();
  applyMotorSettings();
  applyKinematics();

  g_timer = timerBegin(1000000);                              // 1 MHz timer clock
  timerAttachInterrupt(g_timer, &onStepTimer);
  timerAlarm(g_timer, StepGen::TICK_US, true, 0);
  g_last_activity = millis();
}

static void monitorDriver(uint32_t now) {
  static uint32_t lastCheck = 0, otpwSince = 0, lastRetry = 0;
  static uint8_t misses = 0;
  if (now - lastCheck < 250) return;
  lastCheck = now;
  if (g_tmc.online()) {
    uint32_t drv = g_tmc.drvStatus();
    g_tmc_status = tmcStatusFlags(drv);
    g_tmc_temp = tmcTempLevel(drv);
    if (g_enabled) {
      if (g_tmc_status & TMC_OT) raiseFault(Fault::DriverOvertemp);
      else if (g_tmc_status & TMC_SHORT) raiseFault(Fault::DriverShort);
      else if (g_tmc_status & TMC_OTPW) {   // 120 C pre-warning held for 1.5 s
        if (!otpwSince) otpwSince = now ? now : 1;
        if (now - otpwSince > 1500) raiseFault(Fault::DriverOvertemp);
      } else otpwSince = 0;
    }
    if (!g_tmc.configIntact()) {            // the chip forgot its settings: it lost VM or reset
      if (++misses >= 2) {
        misses = 0;
        bool wasEnabled = g_enabled;
        g_tmc.markOffline();
        if (wasEnabled) raiseFault(Fault::DriverLost); else motorDisable();
      }
    } else misses = 0;
  } else if (!g_enabled && !g_sg.running() && now - lastRetry >= 2000) {
    lastRetry = now;                        // keep looking for the chip while idle; settings are re-applied when it returns
    if (g_tmc.begin()) g_motor_dirty = true;
  }
  g_tmc_online = g_tmc.online();
}

void loop() {
  uint32_t now = millis();
  g_router.poll();

  // Host heartbeat: any command addressed to this node counts.
  if (g_disp.handled() != g_last_handled) { g_last_handled = g_disp.handled(); g_last_activity = now; }

  // BOOT button = E-STOP (debounced 30 ms)
  static uint32_t btnSince = 0;
  bool down = digitalRead(pins::BOOT_BUTTON) == LOW;
  if (down && !g_boot_down) {
    if (!btnSince) btnSince = now ? now : 1;
    if (now - btnSince > 30) { g_boot_down = true; raiseFault(Fault::EstopButton); }
  } else if (!down) { g_boot_down = false; btnSince = 0; }

  // Dead-man: the host went quiet while something is active.
  bool active = g_enabled;
  for (int i = 0; i < NUM_OUT; i++) if (g_ch[i].throttle() != 0) active = true;
  if (active && hostTimedOut(now, g_last_activity, g_timeout_ms)) raiseFault(Fault::CommsTimeout);

  if (g_motor_dirty) applyMotorSettings();
  if (g_kin_dirty) applyKinematics();
  monitorDriver(now);

  static uint32_t lastFast = 0;
  if (now - lastFast >= 20) {              // axis readouts and servo/ESC outputs at 50 Hz
    lastFast = now;
    PwmConfig cfg = pwmCfg();
    for (int i = 0; i < NUM_OUT; i++) {
      g_cv[i].pulse = g_ch[i].pulseUs(cfg);
      g_cv[i].state = !g_ch[i].enabled() ? 0 : (g_ch[i].armed(now) || g_cv[i].mode == 1 ? 2 : 1);
      pwmWrite(pins::SERVO[i], g_cv[i].pulse, g_out_freq);
    }
    float s = spd();
    g_pos_deg = stepsToDeg(g_sg.position(), s);
    g_target_deg = stepsToDeg(g_sg.target(), s);
    g_speed_dps = g_sg.speedStepsPerSec() / s;
    g_moving = g_sg.running() ? 1 : 0;
  }
  // Telemetry stream; stops by itself when the host has been silent for 5 s.
  static uint32_t lastStream = 0;
  if (g_stream_hz) {
    if (hostTimedOut(now, g_last_activity, 5000)) g_stream_hz = 0;
    else if (now - lastStream >= 1000u / g_stream_hz) { lastStream = now; sendStream(now); }
  }
  static uint32_t lastSlow = 0;
  if (now - lastSlow >= 250) {
    lastSlow = now;
    g_uptime_s = now / 1000;
    g_heap = ESP.getFreeHeap();
    g_chip_temp = temperatureRead();
    g_crc_err = g_router.decoder(0).crcErrors();
    g_bad_frames = g_router.decoder(0).badFrames();
  }

  if (g_restart_at && (int32_t)(now - g_restart_at) >= 0) {
    motorDisable();
    outputsAllOff();
    ESP.restart();
  }
}
