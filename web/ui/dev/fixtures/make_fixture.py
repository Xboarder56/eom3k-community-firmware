#!/usr/bin/env python3
"""Write device.json, the settings the mock device and the demo page have, from the firmware itself.

The firmware's own configSchema and configList commands (src/api/config.c, with src/config.c,
config_defs.c and src/util) are compiled for this computer, with the stand-ins of tools/ui-render for
the SDK, and asked. Run it after any change to the settings, their ranges or their help texts.

    python3 web/ui/dev/fixtures/make_fixture.py           # write device.json
    python3 web/ui/dev/fixtures/make_fixture.py --check   # exit status 1 if it is out of date

Needs a C compiler (cc) and the submodules (lib/). Build files go to a folder in $TMPDIR.
"""
import argparse
import glob
import json
import os
import re
import subprocess
import sys
import tempfile
import zlib
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
TREE = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
OUT = os.path.join(HERE, "device.json")
UIR = os.path.join(TREE, "tools", "ui-render", "stubs")
CJSON = os.path.join(TREE, "test", "vendor", "cjson")

INCLUDES = [
    os.path.join(HERE, "host"), CJSON, os.path.join(UIR, "include"), UIR,
    os.path.join(TREE, "include"),
    *(os.path.join(TREE, *p) for p in (
        ("lib", "eom-hal"), ("lib", "semver"), ("lib", "mt-actions", "include"),
        ("lib", "mt-accessory-common", "include"), ("components", "u8g2", "csrc"))),
]
FLAGS = ["-O1", "-std=gnu11", "-w", "-fcommon", '-DPROJECT_VER="fixture"']
for name in ("stdio.h", "stdlib.h", "string.h", "unistd.h", "limits.h", "math.h", "sys/stat.h",
             "dirent.h", "assert.h", "freertos/FreeRTOS.h", "freertos/task.h", "esp_timer.h"):
    FLAGS += ["-include", name]
FLAGS += ["-I" + d for d in INCLUDES]

# These must compile. The files of src/util are taken as far as they do; what nothing defines then
# returns 0.
NEEDED = [
    os.path.join(HERE, "host", "dump.c"),
    os.path.join(TREE, "src", "api", "config.c"),
    os.path.join(TREE, "src", "config.c"),
    os.path.join(TREE, "src", "config_defs.c"),
    os.path.join(TREE, "src", "util", "config_schema.c"),
    os.path.join(TREE, "src", "util", "json_print.c"),
    os.path.join(CJSON, "cJSON.c"),
]
# What the linkers of macOS and Linux say of a missing function.
MISSING = re.compile(r"^ *\"_(\w+)\", referenced from|undefined reference to [`'](\w+)", re.M)


def fail(text):
    sys.exit("make_fixture: " + text)


def cc(args):
    return subprocess.run(["cc"] + args, capture_output=True, text=True)


def dump():
    """The fixture as the firmware gives it."""
    if not os.path.exists(os.path.join(TREE, "lib", "eom-hal", "eom-hal.h")):
        fail("lib/eom-hal is empty: check out the submodules")
    build = os.path.join(tempfile.gettempdir(), "eom-fixture-%08x" % zlib.crc32(TREE.encode()))
    os.makedirs(build, exist_ok=True)
    wanted = NEEDED + [f for f in sorted(
        glob.glob(os.path.join(TREE, "src", "util", "*.c")) +
        glob.glob(os.path.join(TREE, "src", "config", "**", "*.c"), recursive=True)) if f not in NEEDED]

    def compile_one(src):
        obj = os.path.join(build, re.sub(r"\W", "_", os.path.relpath(src, TREE)) + ".o")
        return src, obj, cc(FLAGS + ["-c", src, "-o", obj])

    objects = []
    with ThreadPoolExecutor(os.cpu_count() or 4) as pool:
        for src, obj, r in pool.map(compile_one, wanted):
            if r.returncode == 0:
                objects.append(obj)
            elif src in NEEDED:
                fail("%s does not compile on the host:\n%s" % (os.path.relpath(src, TREE), r.stderr[:3000]))

    program = os.path.join(build, "dump")
    r = cc(objects + ["-lm", "-o", program])
    if r.returncode:
        names = sorted({a or b for a, b in MISSING.findall(r.stderr)})
        stubs = os.path.join(build, "stubs.c")
        with open(stubs, "w", encoding="utf-8") as f:
            f.write("".join("long %s() { return 0; }\n" % n for n in names))
        r = cc(["-w", stubs] + objects + ["-lm", "-o", program])
        if r.returncode:
            fail("the link failed:\n" + r.stderr[:3000])
    r = subprocess.run([program], capture_output=True, text=True, timeout=30)
    # What the stand-ins log comes first; the fixture is the last line.
    lines = r.stdout.strip().splitlines()
    if r.returncode or not lines:
        fail("the settings commands failed:\n" + r.stderr[:3000])
    return json.loads(lines[-1])


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--check", action="store_true", help="compare only; exit status 1 if device.json is out of date")
    args = ap.parse_args()
    now = dump()
    count = sum(len(p["items"]) for p in now["schemaPagesHelp"])
    if count < 50 or len(now["configList"]) < count:
        fail("only %d settings, %d values: something is wrong with the host build" % (count, len(now["configList"])))
    if not args.check:
        with open(OUT, "w", encoding="utf-8") as f:
            f.write(json.dumps(now, separators=(",", ":"), ensure_ascii=False) + "\n")
        print("device.json: %d settings" % count)
        return
    with open(OUT, encoding="utf-8") as f:
        kept = json.load(f)
    if kept == now:
        print("device.json is up to date: %d settings" % count)
        return
    items = [{it["key"]: it for p in d["schemaPagesHelp"] for it in p["items"]} for d in (kept, now)]
    keys = sorted(k for k in set(items[0]) | set(items[1]) if items[0].get(k) != items[1].get(k))
    fail("device.json is out of date (%s): run python3 web/ui/dev/fixtures/make_fixture.py"
         % (", ".join(keys[:12]) + (", ..." if len(keys) > 12 else "") or "values or order"))


if __name__ == "__main__":
    main()
