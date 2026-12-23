# Actua firmware architecture (draft)

**Status: design plus a tested core.** The packet codec, the parameter registry, the dispatcher and the router are written and pass host-side tests (`firmware/actua_core/tests/run.sh`). Nothing here has run on a board yet. The hardware drivers, the transports, the motion code, the web UI and the flasher are still to be written.

Actua is a joint controller for specialised robotics and automation. It is not tied to any one arm. The goals:

- One firmware image for every board. The node id and options are stored on the board, not compiled in.
- Serial, BLE, WiFi and CAN carry the same messages, so a tool written for one works on all.
- The firmware describes itself, so the web UI builds its controls from the board and needs no edits when a feature is added.
- Steppers and servos are driven through the same command set.
- The web page can flash the board.

## 1. Layers

```
 Transports (plug-ins)       Core (one copy)                    Features
 ┌───────────────┐          ┌────────────────────────┐        ┌────────────────┐
 │ USB serial    │──┐       │ frame: COBS + CRC16    │        │ stepper axis   │
 │ BLE (GATT)    │──┤       │ router: learn + forward│        │ servo channels │
 │ WiFi WebSocket│──┼──────▶│ dispatcher             │───────▶│ encoder        │
 │ CAN           │──┘       │ registry (params, cmds)│        │ power / thermal│
 └───────────────┘          │ faults, events, config │        │ TMC diagnostics│
  Transport: write(), read()└────────────────────────┘        └────────────────┘
```

A **transport** only moves bytes (`firmware/actua_core/src/link/transport.h`). It knows nothing about packets or commands. Adding a transport means implementing `write()` and `read()`.

The **router** decodes packets from every transport, hands the ones for this node to the dispatcher, and forwards the rest. That is what makes any board a gateway. It learns which transport leads to which address from the `src` of incoming packets, and floods to the other links when it has not learned an address yet. It does not detect loops, so do not wire two gateways in a ring.

The **registry** is the single source of truth. Each parameter or command is declared once. From that one declaration the firmware gets validated get/set over any transport, a change hook for saving to NVS, and a JSON schema the web UI reads.

## 2. Wire format

One packet layout for every transport (little-endian):

| Bytes | Field | Notes |
|---|---|---|
| 0 | version and flags | version 1 in the high nibble. Flag bit 0 = error reply |
| 1 | type | 1 Cmd, 2 Reply, 3 Event, 4 Stream, 5 Log |
| 2 | src | sender address. 0x00 is the host, 0xFF is broadcast |
| 3 | dst | destination address |
| 4–5 | seq | request counter, echoed in the reply |
| 6–7 | id | command, parameter or stream id |
| 8… | payload | 0 to 200 bytes |
| last 2 | CRC-16 | CCITT-FALSE over all earlier bytes |

- **Serial, BLE and WebSocket:** the packet is COBS-encoded and ends with a `0x00` byte. A sender may put an extra `0x00` before a frame; receivers ignore empty frames, so it ends any stray text in front. A receiver that sees garbage resynchronises at the next `0x00`. Bad CRC, wrong version or an oversize frame is dropped and counted.
- **CAN:** the same packet is split into 8-byte CAN frames with a sequence header and reassembled at the far end. The CAN ID layout is **not specified yet**; it is a later task. The older `CAN_MESSAGE_PROTOCOL.md` describes the SixEyes arm test and is not the Actua format.
- **Replies:** the first payload byte is always a status (0 = ok). Non-zero also sets the error flag.
- **Broadcast:** every node applies a broadcast command, but only a PING is answered, so a bus of nodes does not all reply at once.

Reserved command ids (below 0x0100): `0x0001` PING, `0x0002` HELLO, `0x0003` SCHEMA_READ, `0x0010` PARAM_GET, `0x0011` PARAM_SET. Feature commands start at `0x0100`.

Stream packets (type 4) carry telemetry the board sends on its own. Stream id 1 is the axis stream, 23 bytes, little endian: `u32 t_ms, f32 pos_deg, f32 target_deg, f32 speed_dps, u8 flags (1 moving, 2 enabled, 4 fault), u8 driver temperature level, f32 chip temperature C, u8 tmc status`. It is switched on with the `stream hz` command and stops by itself after 5 s of host silence.

## 3. Self-describing device

On connect the page sends HELLO, then reads the schema in chunks with SCHEMA_READ. The schema is JSON:

```json
{"proto":1,"fw":"0.3.0","node":2,
 "params":[{"id":1,"name":"motor.current_ma","type":"u16","min":100,"max":2000,"unit":"mA","flags":3}],
 "cmds":[{"id":256,"name":"move_to","args":"axis:u8,deg:f32"}]}
```

The UI draws one control per parameter (a slider for a ranged number, a toggle for a bool, a read-only readout for a read-only value) and one form per command. A new firmware feature shows up in the UI without any HTML change. The board also validates every write against the same min and max, so the UI cannot push a value the firmware does not accept.

Parameter flags: `1` persist to NVS, `2` live (no reboot), `4` read-only.

## 4. Runtime roles

- **Node id** is stored in NVS and set from the UI. A board with no id claims one using its chip MAC and the UI lets you rename it.
- **Gateway** is a behaviour, not a build. Any board with a host on USB or BLE routes for the others.
- Compile-time switches are for leaving features out to save space, never for choosing a role.

## 5. Planned layout

```
firmware/actua_core/
  src/core/     frame, registry, dispatcher, router                  (written, tested)
  src/link/     transport.h, serial_transport.h (written); later ble/, ws/, can/
  src/hal/      board pins
  src/drivers/  tmc2209, servo/ESC PWM (written); as5600 later
  src/motion/   step generator and axis units (written); later closed loop, timed waypoint buffer
  src/safety/   fault state machine (written); heartbeat and e-stop live in app/main.cpp
  src/app/      main.cpp, parameter store (NVS)
  tests/        host-side tests, no hardware needed
  tools/        actua_probe.py (board checker), make_release.py (builds the web flasher image)
  web/          the control page, flash panel, vendored esptool-js, firmware/manifest.json
```

## 6. Motion model

- **Steppers and servos** are channels with the same `move_to` and trajectory commands. Only the output backend differs.
- **Timestamped waypoints.** A ring buffer is fed continuously and each point carries a time on a shared clock, so boards stay in step and a long motion is not limited by upload size (the arm test capped at 150 events per board).
- **Faults** have a severity and a fixed action (stop, hold, disable). Each is sent as an event with a timestamp and a counter.

## 7. Web interface

One static page, no server:

| Panel | Content |
|---|---|
| Connect | USB serial, BLE or WebSocket, and a list of nodes found on the bus |
| Control | jog, move, homing, servo sliders, waypoint editor |
| Graphs | position, target and error; current; StallGuard; temperature; supply voltage; CAN load and errors. Pause, zoom, CSV export and session recording |
| Diagnostics | TMC2209 flags, encoder magnet status, fault history, per-link quality |
| Config | generated from the schema, with import and export as JSON |
| Console | raw packet and log viewer |
| Flash | see section 8 |

Web Serial and Web Bluetooth work in Chrome and Edge only, on HTTPS or localhost. They do not work in Safari or on iOS. The WebSocket path works in any browser.

## 8. Flashing from the page

The flow is: **choose a release, choose the settings, choose the port, flash.**

1. **Release / application.** A dropdown fed by a `manifest.json` per release (built by CI and hosted with the page). There is one image for the standard board. Extra entries appear only when firmware really differs, for example a bench build or a build without WiFi.
2. **Settings.** Node id, CAN bitrate and similar options are **not baked into the image.** After the flash the page reconnects and writes them with PARAM_SET. This keeps one image per release and means the same settings form works later for a board that is already running.
3. **Port.** The browser shows its own port picker. The page cannot list ports silently, and it needs one click per session.
4. **Flash.** Built on `esp-web-tools` / `esptool-js`. The ESP32-C6's native USB can enter the bootloader automatically, so no button holding is needed.

Later updates use OTA over the existing link, with two partitions, a hash check and rollback. OTA over CAN works but is slow, so it comes last.

The implementation is `web/flash.js` with a vendored esptool-js 0.7.1 (not `esp-web-tools`) and `tools/make_release.py`, which merges the bootloader, partitions and app into one image written at address 0. The manifest lists each release with its size and sha256, and the page checks the hash before flashing.

**Not yet checked:** that the C6 Super Mini enters the bootloader reliably from the browser, and how it behaves when the board is already running the Actua firmware. Both need a real board.

## 9. WiFi

The ESP32-C6 has WiFi, so the board can serve this same page itself and talk WebSocket to it. That gives a phone or laptop a way in with no install. It adds RAM and power cost, so it is a transport behind a build flag, off for boards that need the margin.

## 10. Roadmap

1. Core: codec, registry, dispatcher, router, host tests. **Done.**
2. NVS persistence for flagged parameters, and the USB serial transport. **Done, checked on an ESP32-C6.**
3. A schema-driven page, to prove the contract on a real board. **Done, tried on a board.**
4. Stepper and servo features, ported from the proven bench code, plus ESC output and the safety layer. **Done (0.2.0), checked on a board with a stepper and a servo; ESC modes and the BOOT-button stop untested.**
5. Live graphs (position, speed, temperature) from a telemetry stream. **Written (0.3.0); tested on a PC, not yet seen on a board.** The richer panels in section 7 (current, StallGuard, CAN load) are not built.
6. Flashing from the page. **Written (esptool-js, `web/flash.js`); not yet tried in a browser on a board.** OTA is not started.
7. CAN transport and gateway forwarding, with the CAN framing specified.
8. BLE and WiFi transports, then AS5600 closed loop and waypoints.

## 11. Known risks

- The `joint_node` firmware in this repo has never run on hardware. The new core is built around the parts that were proven on the bench (TMC2209 UART, CAN, AS5600) and what the 4-board arm test showed, not around `joint_node`.
- The safety limits (heartbeat timeout, e-stop) must be tested on a real board with the motor off first, then on.
- The core has only been tested on a PC. Code size, RAM use and timing on the ESP32-C6 are not measured.
