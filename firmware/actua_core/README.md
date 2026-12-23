# actua_core

The transport-independent core of the Actua firmware: packet codec, parameter registry, dispatcher and router. Design and wire format: [docs/firmware-architecture.md](../../docs/firmware-architecture.md).

**Status:** the core is tested on a PC and runs on an ESP32-C6 over USB serial. Firmware 0.2.0 adds a stepper axis, three servo/ESC outputs and a safety layer: checked on a board with a stepper and servo; the ESC modes and the BOOT-button E-STOP are untested. See [HANDOFF.md](HANDOFF.md).

Run the tests (needs only `g++`):

```
sh tests/run.sh
```

Build and flash the board firmware (needs PlatformIO), then check it with the probe tool:

```
pio run -e actua_c6 -t upload
python tools/actua_probe.py COMxx
```

Open the control page: serve `web/` (`python -m http.server 8765 --bind 127.0.0.1` inside it), browse to http://127.0.0.1:8765/ in Chrome or Edge and click Connect.

Plain C++17, no Arduino or STL in `src/`, so it builds the same on the board and on a laptop.

Handoff and next steps: [HANDOFF.md](HANDOFF.md).

Licence: Apache-2.0, see [LICENSE](../../LICENSE).
