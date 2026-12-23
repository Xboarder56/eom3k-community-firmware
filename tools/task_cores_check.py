#!/usr/bin/env python3
"""Every task has its core: the control side on core 1, the network side on core 0.

The main task (the control loop) and the plugin task have core 1; nothing of a higher priority may
join them there, or a page that is loaded or a phone command holds up a control step or a stop
(doc/IDF61.md, "Tasks and cores"). ESP-IDF 4.4 and 6.x start a task that names no core on different
cores, so a task above the idle priority must name its core:

  * a task above the idle priority is made with ...PinnedToCore and core 0; core 1 is for MAIN and
    PLUGIN only (the name of the constant does not matter, the task's name does);
  * a task of the idle priority may be made for either core: it never interrupts the main task;
  * a file that starts a web server sets its core_id to 0;
  * with --built ENV: the tasks ESP-IDF makes itself are on core 0 in that build's sdkconfig.h.

Runs in CI. Comments do not count.

  python3 tools/task_cores_check.py [--root DIR] [--built ENV]     exit 1 and one line per offence
  python3 tools/task_cores_check.py --self-test
"""
import argparse
import os
import re
import sys
import tempfile

FOLDERS = ("src", "include")
ON_CORE_1 = {"MAIN", "PLUGIN"}
CORE_1 = {"1", "CONTROL_CORE"}
CREATE = re.compile(r"\b(xTaskCreate(?:Static)?(?:PinnedToCore)?)\s*\(")
SERVER = re.compile(r"\b(httpd_start|httpd_ssl_start)\s*\(")
SERVER_CORE = re.compile(r"\bcore_id\s*=\s*0\s*;")
# The tasks ESP-IDF makes: the setting (by this version's name or an older one), its value for core 0,
# and whether ESP-IDF 4.4 has it (its timer task is on core 0 without a setting).
BUILT = [
    ("the start-up task", ("CONFIG_ESP_MAIN_TASK_AFFINITY",), "0x0", True),
    ("the timer task", ("CONFIG_ESP_TIMER_TASK_AFFINITY",), "0x0", False),
    ("the Wi-Fi task", ("CONFIG_ESP_WIFI_TASK_PINNED_TO_CORE_0", "CONFIG_ESP32_WIFI_TASK_PINNED_TO_CORE_0"), "1", True),
    ("the Bluetooth controller", ("CONFIG_BTDM_CTRL_PINNED_TO_CORE",), "0", True),
    ("the Bluetooth host", ("CONFIG_BT_NIMBLE_PINNED_TO_CORE",), "0", True),
    ("mDNS", ("CONFIG_MDNS_TASK_AFFINITY",), "0x0", True),
]


def strip_comments(text):
    """The code without comments; strings and line numbers stay."""
    def blank(match):
        found = match.group(0)
        return found if found.startswith('"') else re.sub(r"[^\n]", " ", found)
    return re.sub(r'"(?:\\.|[^"\\\n])*"|//[^\n]*|/\*.*?\*/', blank, text, flags=re.S)


def arguments(code, start):
    """The arguments of the call whose opening bracket is at `start`."""
    depth, piece, found = 0, "", []
    for char in code[start:]:
        if char in "([{":
            depth += 1
            if depth == 1:
                continue
        elif char in ")]}":
            depth -= 1
            if depth == 0:
                found.append(piece.strip())
                return found
        elif char == "," and depth == 1:
            found.append(piece.strip())
            piece = ""
            continue
        piece += char
    return None


def files(root):
    for folder in FOLDERS:
        for path, folders, names in os.walk(os.path.join(root, folder)):
            folders.sort()
            for name in sorted(names):
                if name.endswith((".c", ".h", ".cpp", ".hpp", ".inc")):
                    yield os.path.relpath(os.path.join(path, name), root).replace(os.sep, "/")


def check(root):
    offences, tasks = [], 0
    for name in files(root):
        with open(os.path.join(root, name), encoding="utf-8", errors="replace") as handle:
            code = strip_comments(handle.read())
        idle = {"tskIDLE_PRIORITY"} | set(re.findall(r"#define\s+(\w+)\s+tskIDLE_PRIORITY\s*$", code, flags=re.M))
        for match in CREATE.finditer(code):
            where = "%s:%d" % (name, code.count("\n", 0, match.start()) + 1)
            call, args = match.group(1), arguments(code, match.end() - 1)
            pinned = call.endswith("PinnedToCore")
            if args is None or len(args) != (6 if "Static" not in call else 7) + pinned:
                offences.append("%s: cannot read the arguments of %s" % (where, call))
                continue
            tasks += 1
            task, core = args[1].strip('"'), args[-1] if pinned else "tskNO_AFFINITY"
            if core in CORE_1:
                if task not in ON_CORE_1:
                    offences.append("%s: task %s on core 1: only %s belong there" % (where, task, ", ".join(sorted(ON_CORE_1))))
            elif task in ON_CORE_1:
                offences.append("%s: task %s is made for core %s: it belongs on core 1" % (where, task, core))
            elif core != "0" and args[4] not in idle:
                offences.append("%s: task %s (priority %s) names no core: above the idle priority it must "
                                "(core 0, away from the control loop)" % (where, task, args[4]))
        if SERVER.search(code) and not SERVER_CORE.search(code):
            offences.append("%s: a web server is started and its core_id is not set to 0" % name)
    if tasks == 0:
        offences.append("no task is made in %s: this check reads nothing" % ", ".join(FOLDERS))
    return offences


def check_built(root, env):
    path = os.path.join(root, ".pio", "build", env, "config", "sdkconfig.h")
    config = {}
    with open(path, encoding="utf-8") as handle:
        for line in handle:
            match = re.match(r"#define (CONFIG_\w+) (.*)$", line.strip())
            if match:
                config[match.group(1)] = match.group(2).strip('"')
    offences = []
    if config.get("CONFIG_FREERTOS_UNICORE") == "1":
        offences.append("%s: built for one core" % env)
    idf_4 = "CONFIG_IDF_INIT_VERSION" not in config  # 5.0 and later say their version
    for what, keys, value, in_idf_4 in BUILT:
        if idf_4 and not in_idf_4:
            continue
        if not any(config.get(key) == value for key in keys):
            offences.append("%s: %s is not on core 0 (%s)" % (
                env, what, ", ".join("%s is %s" % (key, config.get(key, "not set")) for key in keys)))
    return offences


def self_test():
    good = {
        "src/main.c": 'h = xTaskCreateStaticPinnedToCore(\n    main_task, "MAIN", SIZE / sizeof(StackType_t), NULL,\n'
                      '    tskIDLE_PRIORITY + 1, stack, &tcb, CONTROL_CORE\n);\n'
                      'xTaskCreateStaticPinnedToCore(f, "PLUGIN", 64, NULL, tskIDLE_PRIORITY, s, &t, 1);\n',
        "src/a.c": '#define P tskIDLE_PRIORITY\nxTaskCreate(f, "A", 1024 * 8, NULL, P, NULL);\n'
                   'xTaskCreatePinnedToCore(f, "B", 64, NULL, tskIDLE_PRIORITY, &h, tskNO_AFFINITY);\n'
                   'xTaskCreatePinnedToCore(f, "C", 64, NULL, 5, &h, 0);\n// xTaskCreate(f, "D", 64, NULL, 5, NULL);\n',
        "src/web.c": "config.core_id = 0;\nerr = httpd_start(&server, &config);\n",
    }
    cases = [
        ("clean tree", {}, 0),
        ("above idle without a core", {"src/b.c": 'xTaskCreate(f, "X", 64, NULL, 2, NULL);\n'}, 1),
        ("above idle for either core", {"src/b.c": 'xTaskCreatePinnedToCore(f, "X", 64, NULL, 5, &h, tskNO_AFFINITY);\n'}, 1),
        ("idle plus one without a core", {"src/b.c": 'xTaskCreateStatic(f, "X", 64, NULL, tskIDLE_PRIORITY + 1, s, &t);\n'}, 1),
        ("another task on core 1", {"src/b.c": 'xTaskCreatePinnedToCore(f, "X", 64, NULL, 5, &h, 1);\n'}, 1),
        ("MAIN left to the scheduler", {"src/main.c": 'xTaskCreateStatic(f, "MAIN", 64, NULL, tskIDLE_PRIORITY + 1, s, &t);\n'
                                                      'xTaskCreateStaticPinnedToCore(f, "PLUGIN", 64, NULL, 0, s, &t, 1);\n'}, 1),
        ("PLUGIN on core 0", {"src/main.c": 'xTaskCreateStaticPinnedToCore(f, "MAIN", 64, NULL, 1, s, &t, 1);\n'
                                            'xTaskCreateStaticPinnedToCore(f, "PLUGIN", 64, NULL, 0, s, &t, 0);\n'}, 1),
        ("a web server without its core", {"src/web.c": "err = httpd_ssl_start(&server, &config);\n"}, 1),
        ("an unreadable call", {"src/b.c": 'xTaskCreate(f, "X", 64);\n'}, 1),
        ("no task at all", {"src/main.c": "", "src/a.c": ""}, 1),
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
    with tempfile.TemporaryDirectory() as root:
        folder = os.path.join(root, ".pio", "build", "x", "config")
        os.makedirs(folder)
        lines = ["#define %s %s" % (keys[0], value) for _, keys, value, _ in BUILT]
        version = ['#define CONFIG_IDF_INIT_VERSION "6.1.1"']
        timer = "#define CONFIG_ESP_TIMER_TASK_AFFINITY 0x0"
        built = [
            ("all on core 0", version + lines, 0),
            ("mDNS elsewhere", version + lines[:-1] + ["#define CONFIG_MDNS_TASK_AFFINITY 0x1"], 1),
            ("no timer setting", version + [line for line in lines if line != timer], 1),
            ("ESP-IDF 4.4, which has no timer setting", [line for line in lines if line != timer], 0),
            ("one core", version + lines + ["#define CONFIG_FREERTOS_UNICORE 1"], 1),
        ]
        for what, text, expected in built:
            with open(os.path.join(folder, "sdkconfig.h"), "w", encoding="utf-8") as handle:
                handle.write("\n".join(text) + "\n")
            found = check_built(root, "x")
            if len(found) != expected:
                failed += 1
                print("FAILED: built, %s: expected %d, found %d: %s" % (what, expected, len(found), found))
    print("task_cores_check self-test: %d cases, %d failed" % (len(cases) + len(built), failed))
    return failed == 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--root", default=os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    parser.add_argument("--built", metavar="ENV")
    parser.add_argument("--self-test", action="store_true")
    options = parser.parse_args()
    if options.self_test:
        return 0 if self_test() else 1
    offences = check(options.root)
    if options.built:
        offences += check_built(options.root, options.built)
    for line in offences:
        print("task_cores_check: " + line)
    if not offences:
        print("task_cores_check: every task has its core%s: OK"
              % (", and ESP-IDF's own are on core 0 in %s" % options.built if options.built else ""))
    return 1 if offences else 0


if __name__ == "__main__":
    sys.exit(main())
