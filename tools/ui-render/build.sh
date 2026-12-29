#!/bin/sh
# ui-render: draw every on-device menu of this firmware tree, on the host. See README.md.
#
#   tools/ui-render/build.sh [--check] [--tree DIR] [--out DIR] [--deps DIR]
#
#   --tree DIR  firmware tree (default: two folders up from this script)
#   --deps DIR  another checkout to take lib/* and components/u8g2 from where --tree has them
#               empty (a worktree whose submodules are not checked out)
#   --out DIR   where shots/, sheets/, rows.tsv and MENUS.md go (default: <tree>/build/ui-render)
#   --check     render everything, write no images; exit non-zero on any problem
#
# Exit status: 0 ok; 1 a menu screen was blank or the walk lost its way; 2 a file under
# src/ui or src/menus did not compile, or the link failed; 3 the render timed out.
# The tree is only read. Build files go to a cache folder in $TMPDIR.
set -u
H="$(cd "$(dirname "$0")" && pwd)"
TREE="$H/../.."; OUT=""; CHECK=""; DEPS=""
while [ $# -gt 0 ]; do
    case "$1" in
        --check) CHECK=1 ;;
        --tree) TREE="$2"; shift ;;
        --deps) DEPS="$2"; shift ;;
        --out) OUT="$2"; shift ;;
        -h|--help) sed -n '2,15p' "$0"; exit 0 ;;
        *) echo "ui-render: unknown argument $1" >&2; exit 2 ;;
    esac
    shift
done
W="$(cd "$TREE" 2>/dev/null && pwd)" || { echo "ui-render: no tree at $TREE" >&2; exit 2; }
[ -f "$W/src/ui/ui.c" ] || { echo "ui-render: $W does not look like the firmware tree (no src/ui/ui.c)" >&2; exit 2; }
# submodules: from the tree, or from --deps where the tree's folder is empty
dep() { if [ -n "$(ls -A "$W/$1" 2>/dev/null)" ] || [ -z "$DEPS" ]; then echo "$W/$1"; else echo "$(cd "$DEPS" && pwd)/$1"; fi; }
HAL=$(dep lib/eom-hal); SEMVER=$(dep lib/semver); MTA=$(dep lib/mt-actions); MTAC=$(dep lib/mt-accessory-common)
U="$(dep components/u8g2)/csrc"
[ -f "$HAL/eom-hal.h" ] && [ -f "$U/u8g2.h" ] || { echo "ui-render: lib/eom-hal or components/u8g2 is empty: check out the submodules, or pass --deps" >&2; exit 2; }
B="${TMPDIR:-/tmp}/ui-render-$(printf %s "$W" | cksum | cut -d' ' -f1)"
mkdir -p "$B/obj" "$B/log"
rm -f "$B"/obj/*.o "$B"/log/*.log "$B/render"
JOBS=$(sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 4)
now() { python3 -c "import time; print(round(time.time(), 2))"; }
T0=$(now)

python3 "$H/gen.py" "$W" "$B" "$U" || exit 2

# u8g2, built once per u8g2 version (fonts: only the ones the firmware names, from gen.py)
UV=$(cat "$U/u8g2.h" "$U/u8g2_d_setup.c" | cksum | cut -d' ' -f1)
if [ ! -f "$B/u8g2-$UV/done" ]; then
    rm -rf "$B"/u8g2-*; mkdir -p "$B/u8g2-$UV"
    ls "$U"/*.c | grep -v 'u8g2_fonts.c\|u8x8_fonts.c' |
        xargs -P "$JOBS" -I{} sh -c 'cc -O1 -w -I"$1" -c "$2" -o "$3/$(basename "$2" .c).o"' _ "$U" {} "$B/u8g2-$UV" || exit 2
    touch "$B/u8g2-$UV/done"
fi
cc -O1 -w -I"$U" -c "$B/fonts_min.c" -o "$B/fonts_min.o" || exit 2

# The firmware sources. src/ui and src/menus must compile. The rest is what the screens may
# call into; a file there that does not compile on the host is left out (and listed), and
# anything it would have provided is auto-stubbed at link time.
# cJSON: the tree's own copy (test/vendor, or any component), else the declarations in stubs/fallback
CJ=$(find "$W/test/vendor" "$W/components" "$W/lib" ${DEPS:+"$DEPS/components" "$DEPS/lib"} -name cJSON.c -not -path '*/.pio/*' 2>/dev/null | head -1)
CJI=""; [ -n "$CJ" ] && CJI="-I$(dirname "$CJ")"
VER=$(git -C "$W" describe --tags --always --dirty 2>/dev/null || echo 0.0.0)
CFLAGS="-O1 -g -std=gnu11 -w -fcommon
 -Dsniprintf=snprintf -Dasiprintf=asprintf -Dpow10f(x)=powf(10.0f,(x)) -DPROJECT_VER=\"$VER\"
 -include stdio.h -include stdlib.h -include string.h -include unistd.h -include limits.h -include math.h -include libgen.h -include assert.h -include dirent.h -include sys/stat.h
 -include freertos/FreeRTOS.h -include freertos/task.h -include esp_timer.h
 -I$H/stubs/include -I$H/stubs -I$B -I$W/include -I$HAL -I$SEMVER
 -I$MTA/include -I$MTAC/include -I$U $CJI -I$H/stubs/fallback"
export CFLAGS B
FATAL=$( { ls "$W"/src/ui/*.c | grep -v '/ui\.c$'; ls "$W"/src/menus/*.c; } )
OPTIONAL=$(ls "$W"/src/pages/*.c "$W"/src/util/*.c "$W"/src/assets/*.c "$W"/src/calibration.c "$W"/src/version.c "$W"/src/config_defs.c "$W"/src/polyfill.c "$W"/src/update_session.c "$W"/src/system/wifi_setup.c "$W"/src/system/accessory_link.c "$SEMVER"/semver.c $CJ 2>/dev/null)
objname() { printf %s "$1" | sed "s|^$W/||; s|^$H/|ui-render/|; s|[/.]|_|g"; }
LIST="$B/sources.txt"; : >"$LIST"
for f in $FATAL $OPTIONAL "$H/render.c" "$H/ui_access.c" "$H"/stubs/*.c; do printf '%s %s\n' "$f" "$(objname "$f")" >>"$LIST"; done
# shellcheck disable=SC2016
xargs -P "$JOBS" -n 2 sh -c 'cc $CFLAGS -DUIRENDER_LANGUAGES="\"'"$W"'/examples/languages\"" -DUIRENDER_UI_C="\"'"$W"'/src/ui/ui.c\"" -c "$0" -o "$B/obj/$1.o" >"$B/log/$1.log" 2>&1 || true' <"$LIST"
FAIL=0; SKIPPED=""
while read -r f o; do
    [ -f "$B/obj/$o.o" ] && continue
    case "$f" in
        "$W"/src/ui/*|"$W"/src/menus/*|"$H"/*)
            echo "ui-render: FAILED to compile ${f#"$W"/}:" >&2; head -20 "$B/log/$o.log" >&2; FAIL=1 ;;
        *) SKIPPED="$SKIPPED ${f#"$W"/}" ;;
    esac
done <"$LIST"
[ -n "$SKIPPED" ] && echo "ui-render: left out (do not compile on the host; see $B/log):$SKIPPED"
[ $FAIL = 0 ] || exit 2

# Link. Symbols nothing defines (SDK calls, the control loop, ...) get a stub that returns 0,
# and are listed, so that a new call shows up but does not stop the render.
link() { cc "$B"/obj/*.o "$B/fonts_min.o" "$B/u8g2-$UV"/*.o "$@" -lm -lpthread -o "$B/render" >"$B/log/link.log" 2>&1; }
if ! link; then
    sed -n 's/^ *"_\([A-Za-z0-9_]*\)", referenced from:.*/\1/p; s/.*undefined reference to `\([A-Za-z0-9_]*\).*/\1/p' "$B/log/link.log" | sort -u >"$B/undefined.txt"
    if [ ! -s "$B/undefined.txt" ]; then cat "$B/log/link.log" >&2; exit 2; fi
    { echo '/* generated by build.sh: symbols nothing defines; each returns 0 */'
      while read -r s; do echo "long $s() { return 0; }"; done <"$B/undefined.txt"; } >"$B/autostubs.c"
    cc -O1 -w -c "$B/autostubs.c" -o "$B/autostubs.o" || exit 2
    link "$B/autostubs.o" || { echo "ui-render: link failed:" >&2; head -40 "$B/log/link.log" >&2; exit 2; }
    echo "ui-render: auto-stubbed (return 0): $(tr '\n' ' ' <"$B/undefined.txt")"
fi
T1=$(now)

if [ -n "$CHECK" ]; then
    "$B/render" --check; RC=$?
    T2=$(now)
    echo "ui-render --check: exit $RC; build $(python3 -c "print(round($T1 - $T0, 1))") s, render $(python3 -c "print(round($T2 - $T1, 1))") s"
    exit $RC
fi
OUT="${OUT:-$W/build/ui-render}"
mkdir -p "$OUT/shots" "$OUT/sheets" || exit 2
OUT="$(cd "$OUT" && pwd)"
rm -f "$OUT"/shots/*.pbm "$OUT"/shots/*.png "$OUT"/sheets/*.png
"$B/render" "$OUT"; RC=$?
[ $RC = 0 ] || [ $RC = 1 ] || exit $RC
python3 "$H/sheet.py" "$OUT" || exit 2
python3 "$H/mkmenus.py" "$OUT" "$W" || exit 2
echo "ui-render: $OUT/sheets, $OUT/MENUS.md ($(python3 -c "print(round($(now) - $T0, 1))") s)"
exit $RC
