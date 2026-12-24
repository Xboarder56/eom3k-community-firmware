#!/bin/sh
# Everything of WiFi Setup that runs on a computer besides the unit tests (pio test -e native):
#   1. the page in the firmware is the page in web/setup;
#   2. the readers of requests, name questions and QR texts, given 620,000 broken inputs, with the
#      address and undefined-behaviour checkers;
#   3. the page in a browser against the firmware's own handlers, sockets and rules (web/setup/test.js).
# Needs cc, python3, node and Playwright (PLAYWRIGHT, CHROMIUM as for web/ui/tests). Asks 127.0.0.1 only.
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
OUT=$(mktemp -d)
python3 "$ROOT/tools/wifi-setup/page.py" --check
"$ROOT/tools/wifi-setup/build.sh" "$OUT" >/dev/null
"$OUT/fuzz-checked"
# Only what failed and the count are shown; the status is the test's.
RC=0
node "$ROOT/web/setup/test.js" >"$OUT/page.log" 2>&1 || RC=$?
grep -v '^ok ' "$OUT/page.log" || true
exit $RC
