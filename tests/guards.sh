#!/bin/sh
# v0.5.9: the screen cover, the mute and Safe Mode, with the REAL hooks (src/game/Hooks.cpp, SafeHooks.cpp) against the stub API. It tests OUR logic only.
set -e
cd "$(dirname "$0")/.."
OUT="${TMPDIR:-/tmp}/gdfwr_guard_tests"
SRC=$(ls src/game/*.cpp src/ui/*.cpp src/core/*.cpp src/analysis/*.cpp | grep -v -e 'src/game/Hooks.cpp' -e 'src/game/SafeHooks.cpp' -e 'src/game/FastSim.cpp')
${CXX:-g++} -std=c++23 -O0 -Wall -Wextra -Wno-unused-parameter -Wno-overloaded-virtual -Itests/syntax-stubs -Isrc -Itests -DGDFWR_VERSION='"test"' \
    tests/test_guards.cpp $SRC -o "$OUT"
"$OUT"
