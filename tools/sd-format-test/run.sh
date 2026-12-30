#!/bin/sh
# Format SD Card, tested on a computer: the firmware's formatting code (src/system/card_format_fat.c) with
# the FatFs of ESP-IDF, on card images in files. No device, no real card.
#
#   tools/sd-format-test/run.sh [--idf DIR]... [--images DIR]
#
#   --idf DIR     an ESP-IDF (default: the ones PlatformIO has installed for this firmware's two builds)
#   --images DIR  keep the images there (sparse files of up to 1 TB; default: a folder of its own in $TMPDIR)
#
# It formats cards of 64 MB to 1 TB, a card with an exFAT file system, one that keeps nothing and ones of
# the wrong size, mounts each again as the device does at its start, writes a recording of an hour, and
# cuts the power at every single write: the card must then be unreadable, complete or not touched, never
# readable without settings. The same with a card that says yes to one write and keeps the old data, and with
# cards that are smaller than they claim. Not in CI: the job for the host tests has no ESP-IDF.
set -eu
H="$(cd "$(dirname "$0")" && pwd)"
W="$(cd "$H/../.." && pwd)"
IDFS=""; IMAGES="${TMPDIR:-/tmp}/sd-format-test"
while [ $# -gt 0 ]; do
    case "$1" in
        --idf) IDFS="$IDFS $2"; shift ;;
        --images) IMAGES="$2"; shift ;;
        *) sed -n '2,15p' "$0"; exit 2 ;;
    esac
    shift
done
if [ -z "$IDFS" ]; then
    for d in "$HOME"/.platformio/packages/framework-espidf*; do
        case "$(cat "$d/version.txt" 2>/dev/null)" in 4.4.6 | 6.1.1) IDFS="$IDFS $d" ;; esac
    done
fi
[ -n "$IDFS" ] || { echo "sd-format-test: no ESP-IDF found: build the firmware once, or pass --idf" >&2; exit 2; }
for d in $IDFS; do
    F="$d/components/fatfs"
    V="$(cat "$d/version.txt")"
    O="$IMAGES/$V"
    mkdir -p "$O"
    OLD=""; case "$V" in 4.*) OLD="-DIDF_4" ;; esac
    echo "ESP-IDF $V"
    cc -std=gnu11 -O1 -g -w $OLD -I"$H/stubs" -I"$W/include" -I"$F/src" -I"$F/diskio" \
        "$H/test.c" "$W/src/system/card_format_fat.c" "$W/src/util/card_format.c" \
        "$F/src/ff.c" "$F/src/ffunicode.c" "$F/port/linux/ffsystem.c" "$F/diskio/diskio.c" -o "$O/test"
    "$O/test" "$O"
done
