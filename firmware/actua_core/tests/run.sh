#!/bin/sh
# Builds and runs the host-side tests (core and parameter store). Needs only g++.
set -e
cd "$(dirname "$0")"
CORE="../src/core/frame.cpp ../src/core/registry.cpp ../src/core/dispatcher.cpp ../src/core/router.cpp"
FLAGS="-std=c++17 -Wall -Wextra -O1"

build() {  # build <output> <sources...>
    out=$1; shift
    if ! g++ $FLAGS "$@" -o "$out" 2>/dev/null; then
        # Some Windows MinGW installs under a path with a space fail at the link step
        # (default-manifest.o). Retry with that one fragment removed from the specs.
        g++ -dumpspecs | sed 's/%{!shared:%:if-exists(default-manifest.o%s)}//' > nomanifest.specs
        g++ -specs=nomanifest.specs $FLAGS "$@" -o "$out"
        rm -f nomanifest.specs
    fi
}

build test_core test_core.cpp $CORE
build test_store test_store.cpp ../src/app/param_store.cpp ../src/core/registry.cpp
build test_motion test_motion.cpp
build sim_node sim_node.cpp ../src/app/param_store.cpp $CORE
./test_core
./test_store
./test_motion

# End to end: the probe tool against the simulated board (the same checks the real board will get)
PY=python; python -c "" >/dev/null 2>&1 || PY=python3
$PY ../tools/actua_probe.py --sim ./sim_node

# The browser protocol code (web/actua.js) against the same simulator
if command -v node >/dev/null 2>&1; then node ../web/test_actua.js ./sim_node; else echo 'node not found: skipped the web protocol test'; fi
rm -f test_core test_core.exe test_store test_store.exe test_motion test_motion.exe sim_node sim_node.exe schema_sample.json
