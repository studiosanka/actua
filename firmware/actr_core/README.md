# actr_core

The transport-independent core of the ACTR firmware: packet codec, parameter registry, dispatcher and router. Design and wire format: [docs/firmware-architecture.md](../../docs/firmware-architecture.md).

**Status:** written and tested on a PC only. There is no ESP32 build, no transport and no hardware code yet.

Run the tests (needs only `g++`):

```
sh tests/run.sh
```

Plain C++17, no Arduino or STL in `src/`, so it builds the same on the board and on a laptop.

Licence: Apache-2.0, see [LICENSE](../../LICENSE).
