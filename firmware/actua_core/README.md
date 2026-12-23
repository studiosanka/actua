# actua_core

The transport-independent core of the Actua firmware: packet codec, parameter registry, dispatcher and router. Design and wire format: [docs/firmware-architecture.md](../../docs/firmware-architecture.md).

**Status:** firmware 0.3.0 for the ESP32-C6: core, USB serial, saved parameters, a stepper axis, three servo/ESC outputs, a safety layer and a telemetry stream. Up to 0.2.0 was checked on boards with a stepper and a servo; the 0.3.0 telemetry stream, the graphs and the web flasher are tested on a PC only. The ESC modes and the BOOT-button E-STOP are untested. See [HANDOFF.md](HANDOFF.md).

Run the tests (needs only `g++`):

```
sh tests/run.sh
```

Build and flash the board firmware (needs PlatformIO), then check it with the probe tool:

```
pio run -e actua_c6 -t upload
python tools/actua_probe.py COMxx
```

The control page (device info, a control per parameter, commands, E-STOP, live graphs of position, speed and temperature with CSV export, a console, and a Flash panel): serve `web/` (`python -m http.server 8765 --bind 127.0.0.1` inside it), browse to http://127.0.0.1:8765/ in Chrome or Edge and click Connect. The Flash panel writes a release listed in `web/firmware/manifest.json`; make a release with `python tools/make_release.py` after a PlatformIO build. `web/vendor/` holds [esptool-js](web/vendor/README.md).

Plain C++17, no Arduino or STL in `src/`, so it builds the same on the board and on a laptop.

Handoff and next steps: [HANDOFF.md](HANDOFF.md).

Licence: Apache-2.0, see [LICENSE](../../LICENSE).
