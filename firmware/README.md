# Firmware

[`actua_core/`](actua_core/) is the Actua firmware, for the ESP32-C6 Super Mini: a stepper axis (TMC2209 over
UART), three servo/ESC outputs, a safety layer, parameters saved in flash, and a binary packet protocol over USB
serial. It comes with a browser page (control, live graphs, flashing). **Status:** run on real boards with a
stepper and a servo; some parts are untested. See [`actua_core/HANDOFF.md`](actua_core/HANDOFF.md) and
[docs/firmware-architecture.md](../docs/firmware-architecture.md).

[`joint_node/`](joint_node/) is the earlier firmware for the SixEyes arm: one PlatformIO project with four build
targets, one per board role (`v1_base`, `v1_shoulder_l`, `v1_shoulder_r`, `v1_elbow`). It builds for all four
roles, but it has **not been tested on hardware** and some modules are stubs. `actua_core` is meant to replace
it. See [`joint_node/docs/README.md`](joint_node/docs/README.md) for what is real and what is not.

To build the Actua firmware: `cd firmware/actua_core`, then `pio run -e actua_c6`. To build one `joint_node` role (needs [PlatformIO](https://platformio.org/)):

```
cd firmware/joint_node
pio run -e v1_base
```

Flashing guide: [docs/03-flash-the-firmware.md](../docs/03-flash-the-firmware.md).

Licence: Apache-2.0, see [LICENSE](../LICENSE).
