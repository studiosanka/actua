# actua_core handoff

For anyone (or any new chat session) picking up the Actua firmware. Read this first, then [docs/firmware-architecture.md](../../docs/firmware-architecture.md) for the design and wire format.

## What this is

Actua is the joint PCB (ESP32-C6 Super Mini, TMC2209 over UART, AS5600 encoder, CAN, servo headers) sold standalone, not tied to the SixEyes arm. `actua_core` is the new transport-independent firmware core. It replaces `firmware/joint_node`, which builds but has never run on hardware and has stub modules.

## Decisions already made

- **Binary frames**, not text: COBS plus CRC-16, one packet layout for every transport.
- **WiFi/WebSocket is included**, as a transport behind a build flag.
- **The core lives in `firmware/actua_core/`** and is plain C++17 with no Arduino and no STL in `src/`, so it builds on a PC and on the board.
- **One firmware image for all boards.** Node id and options are stored on the board (NVS) and set from the UI, never compiled in. Gateway is a runtime behaviour, not a build.
- **Self-describing device.** Parameters and commands are declared once in the registry, and the web UI builds its controls from the JSON schema.
- **Flashing from the page:** pick a release (dropdown fed by a `manifest.json`), pick settings, pick the port, flash. Settings are written with PARAM_SET after the flash, not baked into the image.

## Current state

| Part | State |
|---|---|
| `src/core/frame.*` packet codec (COBS, CRC-16, stream decoder) | written, host-tested |
| `src/core/registry.*` params and commands, JSON schema | written, host-tested |
| `src/core/dispatcher.*` PING, HELLO, SCHEMA_READ, PARAM_GET/SET | written, host-tested |
| `src/core/router.*` multi-transport learn-and-forward | written, host-tested |
| `src/link/transport.h` abstract transport (`write`, `read`) | interface |
| `src/link/serial_transport.h` USB serial transport | **works on a C6** |
| `src/app/param_store.*` + `nvs_kv.h` NVS persistence of `PARAM_PERSIST` params | **works on a C6** (saved value survives a reboot, factory reset restores defaults) |
| `src/app/main.cpp` firmware 0.3.0: core, USB serial, NVS, stepper axis, servo/ESC outputs, safety, telemetry stream | builds (RAM 7.2%, flash 21.4%); 0.1.0 and 0.2.0 **ran on a C6**, the 0.3.0 additions (stream, `device.chip_temp_c`, `tmc.temp_level`) have **not been flashed to a board** |
| `tools/actua_probe.py` host tool that talks to a board (or the simulator) and checks it | works against the board and the host simulator |
| `web/index.html` + `web/actua.js` schema-driven page over Web Serial (Chrome/Edge): connect, device info, a control per parameter, command buttons, E-STOP, packet console, live graphs (position and target, speed, temperature; pause, window, rate, CSV) | protocol and stream decoding tested against the host simulator (9 checks, `node web/test_actua.js`). The page was tried on a board (looked right); **the graphs have not been seen with a live stream** |
| `web/flash.js`, `web/vendor/esptool-js.js`, `web/firmware/manifest.json`, `tools/make_release.py` Flash panel: release dropdown, optional node id (applied after the next connect), checksum check, esptool-js write at address 0, progress | **not tried in a browser or on a board**; the image was built with `merge_bin` but never written through the page |
| `src/motion/step_gen.h` timer-driven trapezoid step generator (ported from the bench generator), `axis_units.h` | **tested on a PC** (tick-level simulation: exact arrival, no overshoot, speed limit, reverse, stop); not run on hardware here |
| `src/drivers/tmc2209_driver.*` (TMCStepper over the single-wire UART) | **runs on a board with a driver and a stepper** (see below) |
| `src/drivers/pwm_channel.h` + `pwm_out.*` servo / ESC outputs on the three signal pins | servo pulses read back correctly on a board; ESC modes tested on a PC only (no ESC available) |
| `src/safety/safety.h` fault latch, host dead-man, BOOT-button E-STOP (in `main.cpp`) | dead-man and `estop` checked on a board; the BOOT button **not tested** |
| Other transports (BLE, WebSocket, CAN) | **not written** |
| AS5600 encoder driver, closed loop, waypoints | **not written** |
| PlatformIO build of the core (`platformio.ini`, env `actua_c6`) | builds with no warnings |

Firmware 0.1.0, tested on one ESP32-C6 Super Mini (2026-12-24): ping, hello, schema, parameter get/set, range and read-only refusal, save, reboot, node-id change and factory reset all passed over USB serial with no motor attached. Not measured: round-trip timing under load, long-run stability, other chips.

## Run the tests

```
cd firmware/actua_core
sh tests/run.sh
```

Needs `g++` and Python. It runs the core tests (4400 checks), the parameter store tests (20 checks), the motion tests (2071 checks), then builds a host simulator of a board (`tests/sim_node.cpp`), runs `tools/actua_probe.py` against it and runs the page's protocol test with Node (`web/test_actua.js`). All passed at the time of writing. On Windows MinGW installs under a path with a space, the link step fails on `default-manifest.o`; `run.sh` detects that and retries with a patched specs file, so no manual step is needed.

## Motion, servo and ESC firmware (checked on a motor and servo board)

**Checked on boards (2026-12-24, 500 mA, gear ratio 1.0, a bare NEMA17 on the bench).** Nothing is energised at boot, the TMC2209 is found over UART and the 4311-byte schema reads back. With a stepper connected `tmc.status` shows 24 (standstill + open load) while the driver is disabled and 16 once enabled, so the open-load flag alone does not mean "no motor". On the motor board: `enable` works; `move_by 20` reached 20.02 degrees in 0.48 s and `move_to 0` returned to 0.00; `stop` mid-move decelerated to a standstill (22.6 to 62.0 degrees at 90 deg/s and 360 deg/s2); the dead-man stopped a running move after the 3 s timeout (fault 2, driver disabled); `estop` mid-move latched fault 6 and disabled the driver; while a fault is latched `enable` and `move_to` are refused; `clear_fault` releases it. After a fault the position counter is kept but the shaft may have slipped with the driver off, so re-zero before trusting it. Servo outputs: for all three channels the pulse readout followed the angle (70 deg 1278 us, 90 deg 1500 us, 110 deg 1722 us) and went to 0 on disable; which physical servo moved was not observed by the tester running this. **Telemetry (0.3.0, not yet run on a board).** `stream hz` (0 to 50, off at boot) makes the board send a Stream packet (type 4, id 1, 23 bytes, little endian: u32 t_ms, f32 pos_deg, f32 target_deg, f32 speed_dps, u8 flags [1 moving, 2 enabled, 4 fault], u8 driver temperature level, f32 chip temperature C, u8 tmc status) at that rate, and stops by itself after 5 s without a command. `device.chip_temp_c` is the ESP32 die temperature; `tmc.temp_level` is 0 below 120 C, then 1 (120), 2 (143), 3 (150), 4 (157). The TMC2209 has no temperature readout, only these thresholds. The page decodes it with `Actua.parseStream`.

**Not yet tested:** the BOOT-button E-STOP, the ESC modes (no ESC available), driver over-temperature and driver-lost behaviour, the 400 Hz output frequency, and anything under load or in the arm.

**Safety model.** Everything is off at boot: driver disabled (EN high), no pulses on the servo/ESC pins. The motor enables only if the TMC2209 answers on UART and no fault is latched. A fault stops the motor at once, disables the driver, forces every ESC throttle to zero, and latches until `clear_fault`; servos hold position. Faults (`safety.fault`): 1 BOOT button, 2 host silent for `safety.timeout_ms` (default 3000, 0 = off) while the motor is enabled or an ESC has throttle, 3 driver lost (TMC forgot its settings, i.e. lost VM), 4 driver over-temperature (OT, or the 120 C pre-warning held 1.5 s), 5 driver short, 6 `estop` command. Any command from the host counts as the heartbeat, so the page's 1 s polling keeps the motor alive and closing the page stops it after the timeout.

**Stepper.** Units are output-shaft degrees. Parameters: `motor.current_ma` (default 500, max 1770), `motor.hold_pct`, `motor.microsteps` (rounded down to a power of two), `motor.stealthchop`, `axis.gear_ratio` (default 1.0, applied at boot), `axis.invert_dir`, `axis.vmax_dps`, `axis.accel_dps2`; read-only `axis.pos_deg`, `target_deg`, `speed_dps`, `moving`, `enabled`, `tmc.online`, `tmc.status` (1 otpw, 2 overtemp, 4 short, 8 open load, 16 standstill). Commands: `enable on`, `move_to deg`, `move_by deg`, `stop` (decelerate), `estop`, `set_zero`, `clear_fault`, `tmc_reinit`. Moves need the motor enabled. There are no soft limits and no closed loop yet (AS5600 not used), so lost steps are not detected.

**Servo / ESC outputs** on GPIO6, 7, 4 (`out1`..`out3`). Each channel has `outN.mode` (0 off, 1 servo, 2 ESC 0 to 100 %, 3 ESC bidirectional -100 to 100 %), `outN.angle_deg`, `outN.throttle_pct`, and read-only `outN.pulse_us` and `outN.state` (0 off, 1 arming, 2 on). Shared: `out.freq_hz` (50 to 400), `out.servo_min_us/max_us` (500 to 2500), `out.esc_min_us/max_us` (1000 to 2000), `out.esc_arm_ms` (2000). The command `out_enable ch,on` starts or stops a channel; channels are never enabled at boot, even if their mode is saved. Changing a channel's mode switches it off first. For an ESC, enabling sends the idle pulse (minimum throttle, or centre for bidirectional) and ignores throttle for `esc_arm_ms`; throttle set during that window is discarded, so it cannot start the motor when arming ends. **Check your ESC's own documentation**: arming rules and the pulse range differ, and the first spin-up should be with the propeller or load removed.

**Test order used (each energising step needs the user's go-ahead).** (1) Motor off and disconnected: read the parameters, check `tmc.online` and `tmc.status`, change values and see them saved. (2) Driver powered, no motor: `enable` should succeed or fail according to `tmc.online`. (3) Motor connected, low current: `enable`, a small `move_by` (5 degrees), `stop`, `estop`, close the page and confirm the timeout stops it, press BOOT and confirm it stops. (4) Servo: mode 1, `out_enable`, move `out1.angle_deg`. (5) ESC with no load: mode 2, `out_enable`, wait for the arm window, raise `out1.throttle_pct` in small steps, then test that closing the page and `estop` return it to idle.

## Next steps, in order

Steps 1 to 5 are done in code; see the table above for what has been seen on a board. Re-run the hardware check with:
```
cd firmware/actua_core
pio run -e actua_c6 -t upload --upload-port COMxx
python tools/actua_probe.py COMxx        # add --set, --reboot, --factory-reset
```
The probe's `demo.value` check only runs against the simulator; on a real board it is skipped. If the upload says the port is busy, a browser tab (Web Serial) or monitor still has it open. If the port does not appear, hold BOOT while plugging in. The board answers to a node id derived from its MAC until you set one.

5. **Flash 0.3.0 and test on hardware:** the stream and graphs, then the Flash panel in a browser (first on a spare board), then the items under "Not yet tested" with the plan above.
6. **Waypoints and shared-clock timing** (the timestamped waypoint buffer from the design), servo slew limiting, soft limits, and closed loop with the AS5600.
7. **CAN transport** with the CAN ID layout specified (it is not yet; `CAN_MESSAGE_PROTOCOL.md` is the old SixEyes arm test format, not Actua).
8. BLE and WiFi transports, more diagnostics, then OTA. (Graphs and web flashing are written, see the table.)

## Gotchas

- Router learns routes from the `src` of incoming packets and floods when unsure. It has **no loop detection**, so never wire two gateways in a ring.
- **Do not print text on the USB serial port.** It carries binary packets. Found on the real board: Arduino library error logs (Preferences) went out on the same port and glued onto a reply, so the host dropped it. Fixed with `-DCORE_DEBUG_LEVEL=0` and a leading `0x00` before every frame (`SerialTransport` and the probe both do it). Boot ROM text at reset cannot be turned off; the leading `0x00` makes the host skip it. Use Log packets for messages.
- Command ids below `0x0100` are reserved for the core. `addCommand` rejects them.
- Packet payload is 0 to 200 bytes. A schema larger than `Dispatcher::SCHEMA_MAX` (6144 bytes) is refused (CmdFailed); the registry holds at most 64 params and 32 commands. The 0.2.0 firmware had 43 parameters and 11 commands, a schema of 4311 bytes; 0.3.0 adds two parameters and one command (roughly 4.5 KB, not re-measured), so about 1.6 KB of room is left: re-measure and raise `SCHEMA_MAX` before adding many more parameters.
- Safety (heartbeat timeout, e-stop) must be tested with the motor off first, then on. Do not energise the motor or enable the driver without the user's go-ahead.
- Web Serial and Web Bluetooth only work in Chrome and Edge on HTTPS or localhost. Not yet checked: that the C6 Super Mini enters the bootloader reliably from the browser, and that the page's Flash panel works (it can only be tried with a browser and a board). `web/flash.js` loads esptool-js with `import()`, so it needs the page served over http://localhost, not opened from a file.

## Related, not firmware

The 3D-printable case is in [hardware/case/](../../hardware/case/) (its own README). It is a separate piece of work.
