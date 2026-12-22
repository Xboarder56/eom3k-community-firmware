#!/usr/bin/env python3
"""The motor has one owner: src/system/motor_output.c.

Only that file writes the motor or reads it from the HAL, and only src/orgasm_control.c, where every
source's rules are, calls the functions that change it (include/system/motor_output.h, "For the
sources"). A second writer would go around the stop, and with pulses the HAL's value is only what the
output is at that moment.

Runs before every build (bin/pio/motor_owner.py) and in CI. Comments and strings do not count.

  python3 tools/motor_owner_check.py [--root DIR]     exit 1 and one line per offence
  python3 tools/motor_owner_check.py --self-test
"""
import argparse
import os
import re
import sys
import tempfile

OWNER = "src/system/motor_output.c"
HEADER = "include/system/motor_output.h"
SOURCES = "src/orgasm_control.c"
# The HAL's motor calls, and what may name them. The panic handler switches the pin off by registers
# (src/system/panic_motor_stop.c) and names neither.
HAL_CALL = re.compile(r"\b(eom_hal_[gs]et_motor_speed|pwm_control_\w*motor\w*)\b")
HAL_ALLOWED = {OWNER}
FOLDERS = ("src", "include", "lib")
# The HAL itself: the header that declares the calls (its code is a library).
SKIP = ("lib/eom-hal/",)


def strip(text):
    """The code without comments and strings; line numbers stay."""
    def blank(match):
        return re.sub(r"[^\n]", " ", match.group(0))
    return re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'', blank, text, flags=re.S)


def source_functions(root):
    """The functions of the header's second half: those that change the motor."""
    with open(os.path.join(root, HEADER), encoding="utf-8") as handle:
        text = handle.read()
    mark = "---- For the sources"
    if mark not in text:
        raise SystemExit("motor_owner_check: %s has no \"%s\" line" % (HEADER, mark))
    first, second = strip(text[:text.index(mark)] + "*/"), strip("/*" + text[text.index(mark):])
    names = set(re.findall(r"\b(motor_output_\w+)\s*\(", second))
    if not names or not re.findall(r"\b(motor_output_\w+)\s*\(", first):
        raise SystemExit("motor_owner_check: cannot read the functions in %s" % HEADER)
    return names


def files(root):
    for folder in FOLDERS:
        for path, folders, names in os.walk(os.path.join(root, folder)):
            folders.sort()
            for name in sorted(names):
                full = os.path.relpath(os.path.join(path, name), root).replace(os.sep, "/")
                if name.endswith((".c", ".h", ".cpp", ".hpp", ".inc")) and not full.startswith(SKIP):
                    yield full


def check(root):
    offences = []
    names = source_functions(root)
    inner = re.compile(r"\b(%s)\b" % "|".join(sorted(names)))
    writes = 0
    for name in files(root):
        with open(os.path.join(root, name), encoding="utf-8", errors="replace") as handle:
            code = strip(handle.read())
        for number, line in enumerate(code.split("\n"), 1):
            for call in HAL_CALL.findall(line):
                if name not in HAL_ALLOWED:
                    offences.append("%s:%d: %s: only %s may call it (use motor_output_speed() to read, "
                                    "orgasm_control_... to drive)" % (name, number, call, OWNER))
                elif call == "eom_hal_set_motor_speed":
                    writes += 1
            for call in inner.findall(line):
                if name not in (OWNER, HEADER, SOURCES):
                    offences.append("%s:%d: %s: only %s may call it" % (name, number, call, SOURCES))
    if writes != 1:
        offences.append("%s: %d writes of the motor, there must be exactly one" % (OWNER, writes))
    return offences


def self_test():
    header = ("uint8_t motor_output_speed(void);\n/* ---- For the sources (orgasm_control.c) ---- */\n"
              "/** Lock held. */\nvoid motor_output_set(uint8_t speed);\nvoid motor_output_stop(void);\n")
    good = {
        HEADER: header,
        OWNER: "void motor_output_set(uint8_t s) {\n    eom_hal_set_motor_speed(s); // eom_hal_set_motor_speed\n}\n",
        SOURCES: "motor_output_set(1);\nmotor_output_stop();\n",
        "src/a.c": "// eom_hal_set_motor_speed(1)\nx = motor_output_speed();\nlog(\"eom_hal_set_motor_speed\");\n",
        "lib/eom-hal/eom-hal.h": "void eom_hal_set_motor_speed(uint8_t speed);\n",
    }
    cases = [
        ("clean tree", {}, 0),
        ("a second writer", {"src/b.c": "void f(void) {\n    eom_hal_set_motor_speed(0);\n}\n"}, 1),
        ("a pointer to the writer", {"src/b.c": "void (*w)(uint8_t) = eom_hal_set_motor_speed;\n"}, 1),
        ("in a header or a library", {"include/b.h": "#define OFF() eom_hal_set_motor_speed(0)\n",
                                      "lib/x/src/x.c": "eom_hal_set_motor_speed(0);\n"}, 2),
        ("a reader of the HAL", {"src/b.c": "if (eom_hal_get_motor_speed() > 0) x();\n"}, 1),
        ("the module's inner half from elsewhere", {"src/api/b.c": "motor_output_set(9); motor_output_stop();\n"}, 2),
        ("two writes in the module", {OWNER: "eom_hal_set_motor_speed(s);\neom_hal_set_motor_speed(0);\n"}, 1),
        ("no write in the module", {OWNER: "/* eom_hal_set_motor_speed(s); */\n"}, 1),
        ("code after a comment on the line", {"src/b.c": "/* x */ eom_hal_set_motor_speed(0); // y\n"}, 1),
    ]
    failed = 0
    for what, extra, expected in cases:
        with tempfile.TemporaryDirectory() as root:
            for name, text in {**good, **extra}.items():
                path = os.path.join(root, name)
                os.makedirs(os.path.dirname(path), exist_ok=True)
                with open(path, "w", encoding="utf-8") as handle:
                    handle.write(text)
            found = check(root)
        if len(found) != expected:
            failed += 1
            print("FAILED: %s: expected %d, found %d: %s" % (what, expected, len(found), found))
    print("motor_owner_check self-test: %d cases, %d failed" % (len(cases), failed))
    return failed == 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--root", default=os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    parser.add_argument("--self-test", action="store_true")
    options = parser.parse_args()
    if options.self_test:
        return 0 if self_test() else 1
    offences = check(options.root)
    for line in offences:
        print("motor_owner_check: " + line)
    if not offences:
        print("motor_owner_check: only %s writes the motor: OK" % OWNER)
    return 1 if offences else 0


if __name__ == "__main__":
    sys.exit(main())
