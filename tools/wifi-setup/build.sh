#!/bin/sh
# Build WiFi Setup for this computer from the firmware's own files: the simulator (sim), and the
# same with the address and undefined-behaviour checkers (sim-checked, fuzz-checked).
#   tools/wifi-setup/build.sh [OUT_DIR]     default: .pio/wifi-setup
# Needs a C compiler (cc) with -fsanitize=address,undefined. See README.md.
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=${1:-$ROOT/.pio/wifi-setup}
mkdir -p "$OUT"
FLAGS="-std=gnu11 -Wall -Wextra -g -I $ROOT/include -I $ROOT/test/test_native/stubs"
SRC="$ROOT/src/util/wifi_setup_core.c $ROOT/src/util/wifi_setup_http.c $ROOT/src/util/dns_catch.c"
SIM="$ROOT/tools/wifi-setup/sim.c $ROOT/src/system/wifi_setup.c $ROOT/src/system/wifi_setup_net.c $SRC"
CHECK="-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer"
cc $FLAGS -O1 $SIM -o "$OUT/sim"
cc $FLAGS -O1 $CHECK $SIM -o "$OUT/sim-checked"
cc $FLAGS -O1 $CHECK "$ROOT/tools/wifi-setup/fuzz.c" $SRC "$ROOT/src/util/qr_small.c" -o "$OUT/fuzz-checked"
echo "$OUT"
