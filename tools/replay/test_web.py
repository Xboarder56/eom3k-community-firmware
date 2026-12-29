#!/usr/bin/env python3
"""Tests of the replay web page (tools/replay/web), on synthetic recordings. No person's data.

    python3 tools/replay/test_web.py

What is tested:
  - the control code compiled to WebAssembly gives, byte for byte, the rows the command line
    tool's host program gives (the same C files, two compilers);
  - the page's own code (reading files, the check, the list of stops) says what replay.py says;
  - the built page is one file that asks the network for nothing, and works in a browser.

Needs Node.js, and clang with the wasm32 target plus wasm-ld (see web/build.py), or a replay.wasm
built elsewhere given as REPLAY_WASM=path. The browser test also needs Playwright for Node with
its Chromium (a node_modules folder that has it can be named with REPLAY_PLAYWRIGHT). Whatever is
missing is skipped with a line that says so; nothing is installed. With REPLAY_WEB_REQUIRE=1 a
missing piece is a failure instead (for the workflow that publishes the page).
"""
import glob
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "web"))
import build as web_build  # noqa: E402
import make_damaged  # noqa: E402
import make_fixture  # noqa: E402
import replay  # noqa: E402

TEST = os.path.join(HERE, "web", "test")
NODE = shutil.which("node")
REQUIRED = os.environ.get("REPLAY_WEB_REQUIRE") == "1"


def wasm_imports(data):
    """[(module, name)] of everything a WebAssembly file asks its host for."""
    def leb(at):
        value = shift = 0
        while True:
            byte = data[at]
            at += 1
            value |= (byte & 0x7F) << shift
            shift += 7
            if not byte & 0x80:
                return value, at

    def name(at):
        size, at = leb(at)
        return data[at:at + size].decode(), at + size

    out = []
    at = 8
    while at < len(data):
        section = data[at]
        size, at = leb(at + 1)
        if section == 2:
            count, p = leb(at)
            for _ in range(count):
                module, p = name(p)
                field, p = name(p)
                kind = data[p]
                p += 1
                if kind == 0:  # a function: its type index
                    _, p = leb(p)
                else:
                    raise ValueError("import %s.%s is not a function" % (module, field))
                out.append((module, field))
        at += size
    return out


class WebTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not NODE:
            if REQUIRED:
                raise RuntimeError("Node.js is not installed")
            raise unittest.SkipTest("Node.js is not installed: the web page's tests need it")
        cls.dir = tempfile.mkdtemp(prefix="replay-web-test-")
        cls.info = replay.Info(replay.build(quiet=True))
        cls.wasm = os.environ.get("REPLAY_WASM")
        if not cls.wasm:
            try:
                cls.wasm = web_build.build_wasm(os.path.join(cls.dir, "replay.wasm"), quiet=True)
            except web_build.BuildError as error:
                shutil.rmtree(cls.dir)
                if REQUIRED:
                    raise
                raise unittest.SkipTest("the control code cannot be compiled to WebAssembly here: %s" % error)
        cls.keys = os.path.join(cls.dir, "keys.json")
        with open(cls.keys, "w") as handle:
            json.dump(web_build.control_keys(), handle)
        cls.files = {}
        for variant in make_fixture.VARIANTS:
            cls.files[variant] = os.path.join(cls.dir, variant + ".csv")
            make_fixture.make(cls.files[variant], None, variant)
        # A change the recording does not name: the limit moved by a plugin's offset, and a file with a
        # hole. And a recording of firmware before 2.1.3, without its settings.
        for variant, name in (("limit-change", "offset"), ("speed-change", "untold"), ("session", "old")):
            with open(cls.files[variant]) as handle:
                text = handle.read()
            if name == "old":
                text = make_fixture.without_settings(text)
            else:
                text = text.replace(",set:sensitivity_threshold=380\n", ",\n").replace(",set:motor_max_speed=250\n", ",\n")
            cls.files[name] = os.path.join(cls.dir, name + ".csv")
            with open(cls.files[name], "w") as handle:
                handle.write(text)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.dir, ignore_errors=True)

    def write(self, name, text):
        path = os.path.join(self.dir, name)
        with open(path, "w") as handle:
            handle.write(text)
        return path

    def lines(self, variant="session"):
        with open(self.files[variant]) as handle:
            return handle.read().splitlines()

    def wasm_host(self, args, stdin=None, repeat=1):
        command = [NODE, os.path.join(TEST, "run_wasm.js"), self.wasm, "--repeat", str(repeat), "--"] + args
        return subprocess.run(command, input=stdin, capture_output=True)

    def native_host(self, args, stdin=None):
        return subprocess.run([self.info.binary] + args, input=stdin, capture_output=True)

    def page_code(self, csv, *options):
        """What the page's code makes of this file (web/test/check_js.js)."""
        command = [NODE, os.path.join(TEST, "check_js.js"), self.wasm, self.keys, csv] + list(options)
        done = subprocess.run(command, capture_output=True, text=True)
        self.assertEqual(done.returncode, 0, done.stderr)
        return json.loads(done.stdout)

    # ---- the control code as WebAssembly ----

    def test_the_module_can_only_compute(self):
        # Its one import ends a run. It has no way to reach a file, a clock or a network.
        with open(self.wasm, "rb") as handle:
            self.assertEqual(wasm_imports(handle.read()), [("env", "exit")])

    def test_it_describes_the_firmware_as_the_command_line_tool_does(self):
        ours, theirs = self.wasm_host(["info"]), self.native_host(["info"])
        self.assertEqual(ours.returncode, 0, ours.stderr)
        self.assertEqual(ours.stdout, theirs.stdout)

    def test_replayed_rows_are_those_of_the_command_line_tool(self):
        options = [[], ["--follow-limit=1"], ["--force-mode=auto"], ["--jitter=300"], ["--jitter-other=0"],
                   ["--at=60000:sensitivity_threshold=300"]]
        changes = [{}, {"sensitivity_threshold": "250"}, {"od_mode": "1"}, {"vibration_mode": "2"},
                   {"vibration_mode": "3"}, {"vibration_mode": "4"},
                   {"od_clench_arousal_boost": "true", "arousal_peak_min_amplitude": "30"},
                   {"cal_enabled": "true", "cal_clench": "260", "cal_ref_clench": "200"},
                   {"arousal_decay_mode": "1", "arousal_early_stop": "true", "arousal_drift_follow_s": "20"},
                   {"use_average_values": "true", "od_episode_tracking": "true", "od_relax_gate": "true"}]
        compared = 0
        for variant, csv in self.files.items():
            rec = replay.load_recording(csv, self.info)
            settings = replay.load_settings(None, self.info, rec)
            for k, option in enumerate(options):
                # Every option with the unchanged settings, every change with one of the options.
                for change in (changes if k == 0 or variant == "session" else changes[:1]):
                    values = dict(settings.values)
                    values.update(change)
                    args = ["replay", "--card=-"] + option + ["%s=%s" % item for item in values.items()]
                    ours, theirs = self.wasm_host(args, rec.text), self.native_host(args, rec.text)
                    what = "%s %s %s" % (variant, option, change)
                    self.assertEqual(theirs.returncode, 0, what)
                    self.assertEqual(ours.returncode, 0, what + ours.stderr.decode())
                    self.assertGreater(len(theirs.stdout), 100000, what)
                    self.assertEqual(hashlib.sha256(ours.stdout).hexdigest(),
                                     hashlib.sha256(theirs.stdout).hexdigest(), what)
                    compared += 1
        self.assertGreaterEqual(compared, 80)

    def test_a_second_run_on_the_same_module_starts_afresh(self):
        csv = self.files["session"]
        rec = replay.load_recording(csv, self.info)
        settings = replay.load_settings(None, self.info, rec)
        args = ["replay", "--card=-"] + ["%s=%s" % item for item in settings.values.items()]
        once = self.wasm_host(args, rec.text)
        again = self.wasm_host(args, rec.text, repeat=4)
        self.assertEqual(once.stdout, again.stdout)
        self.assertEqual(once.stdout, self.native_host(args, rec.text).stdout)

    def test_it_refuses_what_the_command_line_tool_refuses(self):
        rec = replay.load_recording(self.files["session"], self.info)
        for args in (["replay", "--card=-", "no_such_setting=1"], ["replay", "--card=-", "motor_max_speed=many"],
                     ["replay", "--card=-", "--at=5:nothing"], ["nonsense"]):
            ours, theirs = self.wasm_host(args, rec.text), self.native_host(args, rec.text)
            self.assertNotEqual(theirs.returncode, 0, args)
            self.assertEqual(ours.returncode, theirs.returncode, args)
            self.assertEqual(ours.stderr, theirs.stderr, args)

    # ---- the page's own code against replay.py ----

    def python_side(self, csv, assume=None, sets=(), at=(), follow=False, all_auto=False, tolerant=False):
        rec = replay.load_recording(csv, self.info, assume, strict=not tolerant)
        base = replay.load_settings(None, self.info, rec)
        options = ["--at=%d:%s" % (round(seconds * 1000), rest) for seconds, rest in at]
        res = replay.run_host(self.info, rec, base, options)
        check = replay.compare(rec, res, base)
        followed = None
        if check.threshold_rows:
            followed = replay.compare(rec, replay.run_host(self.info, rec, base, options + ["--follow-limit=1"]), base)
        verdict = "pass" if check.ok else "pass-limit" if followed is not None and followed.ok else "fail"
        settings = base.copy()
        for item in sets:
            settings.set(*item.split("=", 1))
        run_options = options + (["--follow-limit=1"] if follow else []) + (["--force-mode=auto"] if all_auto else [])
        res = replay.run_host(self.info, rec, settings, run_options)
        outcome = replay.Outcome(rec, res)
        return {
            "repairs": rec.repairs, "summary": replay.repair_summary(rec, replay.clock),
            "nearBreaks": replay.near_breaks(rec), "syncs": res.syncs,
            "segments": [[seg.first, seg.end, seg.why, seg.step_ms, seg.offset, seg.line, seg.label()]
                         for seg in rec.segments],
            "rows": len(rec), "kind": rec.kind, "textSha": hashlib.sha256(rec.text).hexdigest(),
            "notes": rec.notes + base.notes, "values": base.values, "verdict": verdict,
            "changed": [list(change) for change in rec.settings.changes], "whole": rec.settings.whole(),
            "lines": check.lines, "followedLines": followed.lines if followed else None,
            "hints": len(check.hints),
            "run": {
                "stops": outcome.stops, "permits": outcome.permits, "reports": outcome.reports,
                "edges": outcome.edges, "stopTable": outcome.stop_table(), "autoMs": outcome.auto_ms,
                "motorMs": outcome.motor_ms, "sync": res.sync, "jitter": [list(item) for item in res.jitter],
                "motorPercent": round(100.0 * outcome.motor_ms / outcome.auto_ms) if outcome.auto_ms else None,
                "arousalSum": sum(res.arousal), "motorSum": sum(res.motor),
            },
        }

    def assert_same(self, csv, what, assume=None, sets=(), at=(), follow=False, all_auto=False, tolerant=False):
        options = ["--tolerant"] if tolerant else []
        if assume:
            options += ["--assume", assume]
        for item in sets:
            options += ["--set", item]
        if at:
            options += ["--changes", "\n".join("%s:%s" % item for item in at)]
        options += (["--follow"] if follow else []) + (["--all-auto"] if all_auto else [])
        theirs = self.python_side(csv, assume, sets, at, follow, all_auto, tolerant)
        ours = self.page_code(csv, *options)
        self.assertNotIn("error", ours, what)
        ours["hints"] = len(ours["hints"])
        keys = ["rows", "kind", "textSha", "values", "changed", "whole", "verdict", "lines", "followedLines", "hints"]
        if tolerant:
            keys += ["repairs", "summary", "nearBreaks", "segments"]
            self.assertEqual(ours["run"].pop("syncs"), theirs["syncs"], "%s: syncs" % what)
        else:
            ours["run"].pop("syncs", None)
        keys.append("run")
        # The one note the page words for itself: it has no --assume-mode option to name.
        for key in keys:
            self.assertEqual(ours[key], theirs[key], "%s: %s" % (what, key))
        self.assertEqual(len(ours["notes"]), len(theirs["notes"]), what)
        return ours

    def test_the_page_reads_and_checks_as_replay_py_does(self):
        seen = set()
        for variant, csv in self.files.items():
            seen.add(self.assert_same(csv, variant)["verdict"])
        csv = self.files["session"]
        self.assertEqual(self.assert_same(self.files["untold"], "speed-change, told",
                                          at=[(70, "motor_max_speed=250")])["verdict"], "pass")
        self.assertEqual(seen, {"pass", "pass-limit", "fail"})

    def test_the_page_takes_the_settings_from_the_recording_as_replay_py_does(self):
        self.assertTrue(self.assert_same(self.files["session"], "whole")["whole"])
        for variant, change in (("limit-change", ["sensitivity_threshold", "380"]), ("speed-change", ["motor_max_speed", "250"])):
            said = self.assert_same(self.files[variant], variant)
            self.assertEqual([item[1:] for item in said["changed"]], [change])
            self.assertEqual(said["verdict"], "pass")
            # Varied: as set for the whole recording. Another one varied: the change stays.
            self.assert_same(self.files[variant], variant + ", varied", sets=[change[0] + "=200"])
            self.assert_same(self.files[variant], variant + ", another", sets=["arousal_peak_min_amplitude=40"])
        old = self.assert_same(self.files["old"], "old")
        self.assertFalse(old["whole"])
        self.assertEqual(old["values"], {})
        self.assertEqual(sum("made before 2.1.3" in note for note in old["notes"]), 1)
        lines = self.lines()
        short = self.assert_same(self.write("few-rows.csv", "\n".join(lines[:4]) + "\n"), "few rows")
        self.assertIn("of its settings", " ".join(short["notes"]))
        odd = list(lines)
        odd[1] = odd[1].replace("|set:motor_max_speed=200", "|set:motor_max_speed=999")
        odd[2] += "|set:future_setting=7|set:wifi_ssid=3"
        odd[900] += "|".join(["set:cal_enabled=2", "set:=5", "set:od_mode=1.5", "set:od_mode=1", "set:__proto__=1",
                              "plugin:smart-lock=0.2.0", "settings=x"])
        path = self.write("odd-settings.csv", "\n".join(odd) + "\n")
        for tolerant in (False, True):
            said = self.assert_same(path, "odd names", tolerant=tolerant)
            self.assertEqual([item[1:] for item in said["changed"]][-1], ["od_mode", "1"])
        # A file with parts: each begins with the settings in force there.
        with open(self.files["speed-change"]) as handle:
            for name, (data, expected) in make_damaged.cases(handle.read()).items():
                if name not in ("gap", "restart", "appended", "combined"):
                    continue
                path = os.path.join(self.dir, "parts-" + name + ".csv")
                with open(path, "wb") as out:
                    out.write(data)
                self.assertEqual(self.assert_same(path, name, tolerant=True)["verdict"], "pass", name)

    def test_the_page_lists_stops_as_replay_py_does(self):
        csv = self.files["session"]
        for sets in (["od_clench_arousal_boost=off", "od_mode=rhythmic"], ["vibration_mode=depletion"],
                     ["cooldown_random_ms=0", "cooldown_delay_ms=0x7D0"]):
            self.assert_same(csv, str(sets), sets=sets)
        self.assert_same(csv, "all auto", all_auto=True)
        self.assert_same(self.files["limit-change"], "follow", follow=True, sets=["arousal_peak_min_amplitude=40"])
        low = self.assert_same(csv, "low", sets=["sensitivity_threshold=300"])
        high = self.assert_same(csv, "high", sets=["sensitivity_threshold=900"])
        self.assertGreater(len(low["run"]["stops"]), len(high["run"]["stops"]))
        self.assertEqual(len(low["run"]["stopTable"]), len(low["run"]["stops"]))

    def test_the_page_reads_damaged_and_older_files_as_replay_py_does(self):
        lines = self.lines()
        cut = self.write("cut.csv", "\r\n".join(lines) + "\r\n" + "280123,12")
        self.assertIn("cut short", " ".join(self.assert_same(cut, "cut")["notes"]))
        first = lines[1].split(",")
        first[0] = str(2 ** 32 - 30)
        wrap = self.write("wrap.csv", "\n".join([lines[0], ",".join(first)] + lines[2:]) + "\n")
        self.assertIn("2^32", " ".join(self.assert_same(wrap, "wrap")["notes"]))
        newer = list(lines)
        newer[20] += "something_new"
        self.assert_same(self.write("newer.csv", "﻿" + "\n".join(newer) + "\n\n"), "newer")
        end = next(k for k, line in enumerate(lines) if "mode_manual" in line)
        for columns in (12, 6):
            old = self.write("old%d.csv" % columns, "\n".join(",".join(line.split(",")[:columns]) for line in lines[:end]) + "\n")
            self.assertIn("older format", self.page_code(old)["error"])
            self.assert_same(old, "old %d" % columns, assume="auto")
        nomode = list(lines)
        nomode[1] = nomode[1].replace("mode_auto", "")
        path = self.write("nomode.csv", "\n".join(nomode) + "\n")
        self.assertIn("does not name the mode", self.page_code(path)["error"])
        self.assert_same(path, "no mode", assume="auto")

    def test_the_page_reads_with_repairs_as_replay_py_does(self):
        csv = self.files["session"]
        with open(csv) as handle:
            cases = make_damaged.cases(handle.read())
        for name, (data, expected) in sorted(cases.items()):
            with self.subTest(name):
                path = os.path.join(self.dir, "damaged-" + name + ".csv")
                with open(path, "wb") as handle:
                    handle.write(data)
                if "error" in expected:
                    ours = self.page_code(path, "--tolerant", *(["--assume", expected["assume"]]
                                                                         if expected.get("assume") else []))
                    self.assertIn(expected["error"], ours.get("error", ""))
                    continue
                ours = self.assert_same(path, name, assume=expected.get("assume"), tolerant=True)
                self.assertEqual(ours["rows"], expected["rows"])
                self.assertEqual([seg[2] for seg in ours["segments"]], expected["segments"])
        # A clean file: the same with and without repairs.
        clean = self.page_code(csv, "--tolerant")
        strict = self.page_code(csv)
        for key in ("rows", "textSha", "lines", "notes"):
            self.assertEqual(clean[key], strict[key], key)
        self.assertEqual(clean["summary"], [])
        # And a what-if change on a file with breaks.
        self.assert_same(os.path.join(self.dir, "damaged-combined.csv"), "combined, limit 400",
                         sets=["sensitivity_threshold=400"], at=[(100, "motor_max_speed=180")], tolerant=True)

    def test_the_page_reads_the_firmware_named_in_the_first_row_as_replay_py_does(self):
        csv = self.files["session"]
        lines = self.lines()
        own = replay.firmware_version()
        for version in ("2.1.1-dev.17+core", own):
            marked = list(lines)
            marked[1] += "|recording_start=" + version
            path = self.write("versioned.csv", "\n".join(marked) + "\n")
            for options in ((), ("--tolerant",)):
                ours = self.page_code(path, "--firmware", own, *options)
                rec = replay.load_recording(path, self.info, strict=not options)
                self.assertEqual(ours["recordedVersion"], version)
                self.assertEqual(ours["versionNote"], replay.version_note(rec, own))
                self.assertEqual(ours["textSha"], self.page_code(csv, *options)["textSha"])
                self.assertEqual(len(ours["notes"]), len(self.page_code(csv, *options)["notes"]))
        self.assertIsNone(self.page_code(csv, "--firmware", own)["versionNote"])

    def test_the_page_refuses_what_replay_py_refuses(self):
        lines = self.lines()
        cases = {
            "is empty": self.write("empty.csv", ""),
            "no header line": self.write("bare.csv", "0,1200,1200,0,0,500\n"),
            "JSON file, not a recording": self.write("config.json", '{\n  "sensitivity_threshold": 500\n}\n'),
            "expected first line: millis,pressure": self.write("other.csv", "time,pressure,arousal\n1,2,3\n"),
            "line 51: 2 columns, expected 13": self.write("short.csv", "\n".join(lines[:50] + ["12,13"] + lines[50:]) + "\n"),
            "line 51: ": self.write("text.csv", "\n".join(lines[:50] + [lines[50].replace(",", ",x", 1)] + lines[51:]) + "\n"),
            "the time goes backwards": self.write("joined.csv", "\n".join(lines[:100] + lines[1:100]) + "\n"),
            "fewer than two rows": self.write("one.csv", "\n".join(lines[:2]) + "\n"),
            "outside what the device writes": self.write("high.csv", "\n".join(lines[:9] + [lines[9].replace(",", ",9", 1)] + lines[10:]) + "\n"),
        }
        for expected, path in cases.items():
            with self.assertRaises(replay.ReplayError) as theirs:
                replay.load_recording(path, self.info)
            self.assertIn(expected, str(theirs.exception))
            self.assertIn(expected, self.page_code(path)["error"], expected)
        csv = self.files["session"]
        for text in ("x", "5:nothing=1", "5:motor_max_speed=many", "5:wifi_ssid=a"):
            self.assertIn("line 1", self.page_code(csv, "--changes", text)["error"], text)

    # ---- the page ----

    def page(self):
        if not hasattr(WebTest, "_page"):
            WebTest._page = web_build.build_page(self.wasm, os.path.join(self.dir, "site"), quiet=True)
        return WebTest._page

    def test_the_page_is_one_file_that_asks_the_network_for_nothing(self):
        with open(self.page(), encoding="utf-8") as handle:
            text = handle.read()
        self.assertEqual(os.listdir(os.path.dirname(self.page())), ["index.html"])
        # The bar of the project's site (web/site): its links, which nothing loads by itself, its font, which is
        # inside the page, and the theme, the one thing kept in the browser. Each is there once, as it is known.
        bar = web_build.sitebar.bar("Replay")
        self.assertFalse(any(word in bar for word in (" src=", "<script", "<img", "<link", "style=", " on")))
        for known in (bar, web_build.sitebar.font_css(), web_build.sitebar.THEME_SCRIPT,
                      "localStorage.setItem('eom.theme', JSON.stringify(t));"):
            self.assertEqual(text.count(known), 1, known[:80])
            text = text.replace(known, "")
        for word in ("http://", "https://", "//cdn", "fetch(", "XMLHttpRequest", "WebSocket(", "sendBeacon",
                     "EventSource", "localStorage", "sessionStorage", "indexedDB", "document.cookie", "<link", "<img",
                     "<iframe", "@import", "url("):
            self.assertFalse(word in text, "the page contains " + word)
        self.assertTrue("connect-src 'none'" in text)
        self.assertTrue("default-src 'none'" in text)
        self.assertTrue("font-src data:;" in text)
        self.assertEqual(text.count("<script"), 4)  # three pieces of data, one program (and the theme's line)
        self.assertFalse(" src=" in text)
        self.assertFalse(self.dir in text)
        self.assertFalse(os.path.expanduser("~") in text)
        self.assertTrue(replay.control_id() in text)
        self.assertTrue("not advice on what the settings should" in text)

    def test_the_checked_in_example_is_what_make_fixture_makes(self):
        # web/example/ is a build input kept in the repository; it must stay reproducible from
        # make_fixture.py (variant "example", fixed seed), and be synthetic.
        csv = os.path.join(self.dir, "fresh.csv")
        web_build.make_example(csv)
        with open(csv, "rb") as a, open(web_build.EXAMPLE_CSV, "rb") as b:
            self.assertEqual(a.read(), b.read(), "%s is not what a fresh making gives: run `python3 tools/replay/web/build.py "
                             "--make-example`" % os.path.relpath(web_build.EXAMPLE_CSV, HERE))
        second = os.path.join(self.dir, "fresh2.csv")
        web_build.make_example(second)
        with open(csv, "rb") as a, open(second, "rb") as b:
            self.assertEqual(a.read(), b.read(), "making the example twice gives two files")

    def test_the_page_holds_the_checked_in_example_and_its_size_is_modest(self):
        import base64
        import gzip
        with open(self.page(), encoding="utf-8") as handle:
            text = handle.read()
        start = text.index('<script id="replay-example" type="application/json">') + len('<script id="replay-example" type="application/json">')
        data = json.loads(text[start:text.index("</script>", start)])
        with open(web_build.EXAMPLE_CSV, "rb") as handle:
            self.assertEqual(gzip.decompress(base64.b64decode(data)), handle.read())
        self.assertLess(len(data), 250 * 1024)

    def test_the_page_works_in_a_browser(self):
        csv = self.files["session"]
        rec = replay.load_recording(csv, self.info)
        settings = replay.load_settings(None, self.info, rec)
        stops = len(replay.run_host(self.info, rec, settings).event_rows(("denial",)))
        settings.set("sensitivity_threshold", "300")
        lower = len(replay.run_host(self.info, rec, settings).event_rows(("denial",)))
        self.assertNotEqual(stops, lower)
        bare = replay.load_recording(self.files["old"], self.info)
        without = len(replay.run_host(self.info, bare, replay.load_settings(None, self.info, bare)).event_rows(("denial",)))
        # What replay.py says of the orgasm reports in series mode.
        said = subprocess.run([sys.executable, os.path.join(HERE, "replay.py"), "run", csv, "--od-mode", "series"],
                              capture_output=True, text=True)
        series = next(line for line in said.stdout.splitlines() if line.startswith("Orgasm reports"))
        self.assertIn("(series)", series)
        lines = self.lines()
        end = next(k for k, line in enumerate(lines) if "mode_manual" in line)
        old = self.write("old-format.csv", "\n".join(",".join(line.split(",")[:12]) for line in lines[:end]) + "\n")
        with open(csv) as handle:
            damaged = os.path.join(self.dir, "browser-damaged.csv")
            with open(damaged, "wb") as out:
                out.write(make_damaged.cases(handle.read())["combined"][0])
        example_rows = os.path.join(self.dir, "example-rows.csv")
        done = subprocess.run([sys.executable, os.path.join(HERE, "replay.py"), "run", web_build.EXAMPLE_CSV,
                               "--rows", example_rows],
                              capture_output=True, text=True)
        self.assertEqual(done.returncode, 0, done.stderr)
        with open(example_rows) as handle:
            example_stops = sum("denial" in line.split(",")[12].split("|") for line in handle.read().splitlines()[1:])
        self.assertGreaterEqual(example_stops, 4)  # several approaches that end in a stop
        expect = self.write("expect.json", json.dumps({
            "example": {"rows": example_rows, "stops": example_stops},
            "seriesReports": series, "stops": stops, "limit": 300, "stopsAtLimit": lower, "limitChange": self.files["limit-change"],
            "offset": self.files["offset"], "speedChange": self.files["speed-change"],
            "noSettings": self.files["old"], "noSettingsStops": without, "speedAt": "70:motor_max_speed=250", "old": old,
            "damaged": damaged, "damagedSays": "Read with repairs: 56 damaged lines skipped, 2 rows repaired, 2 restarts, 1 gap.",
            "versioned": self.write("browser-versioned.csv", "\n".join(
                [lines[0], lines[1] + "|recording_start=0.0.1-elsewhere"] + lines[2:]) + "\n"),
            "firmware": replay.firmware_version(),
        }))
        folders = [os.environ.get("REPLAY_PLAYWRIGHT")] if os.environ.get("REPLAY_PLAYWRIGHT") else [""]
        folders += sorted(glob.glob(os.path.expanduser("~/.npm/_npx/*/node_modules")), reverse=True)
        reasons = []
        for folder in folders:
            if folder and not glob.glob(os.path.join(folder, "playwright*")):
                continue
            env = dict(os.environ)
            if folder:
                env["NODE_PATH"] = folder
            done = subprocess.run([NODE, os.path.join(TEST, "smoke.js"), self.page(), csv, expect],
                                  capture_output=True, text=True, env=env, timeout=300)
            try:
                said = json.loads(done.stdout.strip().splitlines()[-1])
            except (ValueError, IndexError):
                self.fail("the browser test gave no result: " + done.stdout + done.stderr)
            if "skipped" in said:
                reasons.append(said["skipped"])
                continue
            self.assertEqual(said["problems"], [])
            self.assertEqual(said["requests"], 1)  # the page itself
            return
        why = "; ".join(sorted(set(reasons))) or "the Playwright package for Node was not found"
        if REQUIRED:
            self.fail("no browser test: " + why)
        self.skipTest("no browser test: " + why)


if __name__ == "__main__":
    unittest.main(verbosity=2)
