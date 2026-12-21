#!/bin/sh
# Builds and runs the host-side core tests. Needs only g++.
set -e
cd "$(dirname "$0")"
SRC="test_core.cpp ../src/core/frame.cpp ../src/core/registry.cpp ../src/core/dispatcher.cpp ../src/core/router.cpp"
FLAGS="-std=c++17 -Wall -Wextra -O1"
if ! g++ $FLAGS $SRC -o test_core 2>/dev/null; then
    # Some Windows MinGW installs under a path with a space fail at the link step
    # (default-manifest.o). Retry with that one fragment removed from the specs.
    g++ -dumpspecs | sed 's/%{!shared:%:if-exists(default-manifest.o%s)}//' > nomanifest.specs
    g++ -specs=nomanifest.specs $FLAGS $SRC -o test_core
    rm -f nomanifest.specs
fi
./test_core
rm -f test_core test_core.exe schema_sample.json
