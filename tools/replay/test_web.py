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
            csv = os.path.join(cls.dir, variant + ".csv")
            config = os.path.join(cls.dir, variant + ".json")
            make_fixture.make(csv, config, variant)
            cls.files[variant] = (csv, config)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.dir, ignore_errors=True)

    def write(self, name, text):
        path = os.path.join(self.dir, name)
        with open(path, "w") as handle:
            handle.write(text)
        return path

    def lines(self, variant="session"):
        with open(self.files[variant][0]) as handle:
            return handle.read().splitlines()

    def wasm_host(self, args, stdin=None, repeat=1):
        command = [NODE, os.path.join(TEST, "run_wasm.js"), self.wasm, "--repeat", str(repeat), "--"] + args
        return subprocess.run(command, input=stdin, capture_output=True)

    def native_host(self, args, stdin=None):
        return subprocess.run([self.info.binary] + args, input=stdin, capture_output=True)

    def page_code(self, csv, config, *options):
        """What the page's code makes of these files (web/test/check_js.js)."""
        command = [NODE, os.path.join(TEST, "check_js.js"), self.wasm, self.keys, csv, config] + list(options)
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
        for variant, (csv, config) in self.files.items():
            rec = replay.load_recording(csv, self.info)
            settings = replay.load_settings(config, self.info)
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
        csv, config = self.files["session"]
        rec = replay.load_recording(csv, self.info)
        settings = replay.load_settings(config, self.info)
        args = ["replay", "--card=-"] + ["%s=%s" % item for item in settings.values.items()]
        once = self.wasm_host(args, rec.text)
        again = self.wasm_host(args, rec.text, repeat=4)
        self.assertEqual(once.stdout, again.stdout)
        self.assertEqual(once.stdout, self.native_host(args, rec.text).stdout)

    def test_it_refuses_what_the_command_line_tool_refuses(self):
        rec = replay.load_recording(self.files["session"][0], self.info)
        for args in (["replay", "--card=-", "no_such_setting=1"], ["replay", "--card=-", "motor_max_speed=many"],
                     ["replay", "--card=-", "--at=5:nothing"], ["nonsense"]):
            ours, theirs = self.wasm_host(args, rec.text), self.native_host(args, rec.text)
            self.assertNotEqual(theirs.returncode, 0, args)
            self.assertEqual(ours.returncode, theirs.returncode, args)
            self.assertEqual(ours.stderr, theirs.stderr, args)

    # ---- the page's own code against replay.py ----

    def python_side(self, csv, config, assume=None, sets=(), at=(), follow=False, all_auto=False, tolerant=False):
        rec = replay.load_recording(csv, self.info, assume, strict=not tolerant)
        base = replay.load_settings(config, self.info)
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

    def assert_same(self, csv, config, what, assume=None, sets=(), at=(), follow=False, all_auto=False, tolerant=False):
        options = ["--tolerant"] if tolerant else []
        if assume:
            options += ["--assume", assume]
        for item in sets:
            options += ["--set", item]
        if at:
            options += ["--changes", "\n".join("%s:%s" % item for item in at)]
        options += (["--follow"] if follow else []) + (["--all-auto"] if all_auto else [])
        theirs = self.python_side(csv, config, assume, sets, at, follow, all_auto, tolerant)
        ours = self.page_code(csv, config, *options)
        self.assertNotIn("error", ours, what)
        ours["hints"] = len(ours["hints"])
        keys = ["rows", "kind", "textSha", "values", "verdict", "lines", "followedLines", "hints"]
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
        for variant, (csv, config) in self.files.items():
            seen.add(self.assert_same(csv, config, variant)["verdict"])
        csv, config = self.files["session"]
        self.assert_same(csv, "defaults", "defaults")
        self.assertEqual(self.assert_same(*self.files["speed-change"], "speed-change, told",
                                          at=[(70, "motor_max_speed=250")])["verdict"], "pass")
        self.assertEqual(seen, {"pass", "pass-limit", "fail"})

    def test_the_page_lists_stops_as_replay_py_does(self):
        csv, config = self.files["session"]
        for sets in (["od_clench_arousal_boost=off", "od_mode=rhythmic"], ["vibration_mode=depletion"],
                     ["cooldown_random_ms=0", "cooldown_delay_ms=0x7D0"]):
            self.assert_same(csv, config, str(sets), sets=sets)
        self.assert_same(csv, config, "all auto", all_auto=True)
        self.assert_same(*self.files["limit-change"], "follow", follow=True, sets=["arousal_peak_min_amplitude=40"])
        low = self.assert_same(csv, config, "low", sets=["sensitivity_threshold=300"])
        high = self.assert_same(csv, config, "high", sets=["sensitivity_threshold=900"])
        self.assertGreater(len(low["run"]["stops"]), len(high["run"]["stops"]))
        self.assertEqual(len(low["run"]["stopTable"]), len(low["run"]["stops"]))

    def test_the_page_reads_damaged_and_older_files_as_replay_py_does(self):
        config = self.files["session"][1]
        lines = self.lines()
        cut = self.write("cut.csv", "\r\n".join(lines) + "\r\n" + "280123,12")
        self.assertIn("cut short", " ".join(self.assert_same(cut, config, "cut")["notes"]))
        first = lines[1].split(",")
        first[0] = str(2 ** 32 - 30)
        wrap = self.write("wrap.csv", "\n".join([lines[0], ",".join(first)] + lines[2:]) + "\n")
        self.assertIn("2^32", " ".join(self.assert_same(wrap, config, "wrap")["notes"]))
        newer = list(lines)
        newer[20] += "something_new"
        self.assert_same(self.write("newer.csv", "﻿" + "\n".join(newer) + "\n\n"), config, "newer")
        end = next(k for k, line in enumerate(lines) if "mode_manual" in line)
        for columns in (12, 6):
            old = self.write("old%d.csv" % columns, "\n".join(",".join(line.split(",")[:columns]) for line in lines[:end]) + "\n")
            self.assertIn("older format", self.page_code(old, config)["error"])
            self.assert_same(old, config, "old %d" % columns, assume="auto")
        nomode = list(lines)
        nomode[1] = nomode[1].replace("mode_auto", "")
        path = self.write("nomode.csv", "\n".join(nomode) + "\n")
        self.assertIn("does not name the mode", self.page_code(path, config)["error"])
        self.assert_same(path, config, "no mode", assume="auto")

    def test_the_page_reads_with_repairs_as_replay_py_does(self):
        csv, config = self.files["session"]
        with open(csv) as handle:
            cases = make_damaged.cases(handle.read())
        for name, (data, expected) in sorted(cases.items()):
            with self.subTest(name):
                path = os.path.join(self.dir, "damaged-" + name + ".csv")
                with open(path, "wb") as handle:
                    handle.write(data)
                if "error" in expected:
                    ours = self.page_code(path, config, "--tolerant", *(["--assume", expected["assume"]]
                                                                         if expected.get("assume") else []))
                    self.assertIn(expected["error"], ours.get("error", ""))
                    continue
                ours = self.assert_same(path, config, name, assume=expected.get("assume"), tolerant=True)
                self.assertEqual(ours["rows"], expected["rows"])
                self.assertEqual([seg[2] for seg in ours["segments"]], expected["segments"])
        # A clean file: the same with and without repairs.
        clean = self.page_code(csv, config, "--tolerant")
        strict = self.page_code(csv, config)
        for key in ("rows", "textSha", "lines", "notes"):
            self.assertEqual(clean[key], strict[key], key)
        self.assertEqual(clean["summary"], [])
        # And a what-if change on a file with breaks.
        self.assert_same(os.path.join(self.dir, "damaged-combined.csv"), config, "combined, limit 400",
                         sets=["sensitivity_threshold=400"], at=[(100, "motor_max_speed=180")], tolerant=True)

    def test_the_page_reads_the_firmware_named_in_the_first_row_as_replay_py_does(self):
        csv, config = self.files["session"]
        lines = self.lines()
        own = replay.firmware_version()
        for version in ("2.1.1-dev.17+core", own):
            marked = list(lines)
            marked[1] += "|recording_start=" + version
            path = self.write("versioned.csv", "\n".join(marked) + "\n")
            for options in ((), ("--tolerant",)):
                ours = self.page_code(path, config, "--firmware", own, *options)
                rec = replay.load_recording(path, self.info, strict=not options)
                self.assertEqual(ours["recordedVersion"], version)
                self.assertEqual(ours["versionNote"], replay.version_note(rec, own))
                self.assertEqual(ours["textSha"], self.page_code(csv, config, *options)["textSha"])
                self.assertEqual(len(ours["notes"]), len(self.page_code(csv, config, *options)["notes"]))
        self.assertIsNone(self.page_code(csv, config, "--firmware", own)["versionNote"])

    def test_the_page_refuses_what_replay_py_refuses(self):
        config = self.files["session"][1]
        lines = self.lines()
        cases = {
            "is empty": self.write("empty.csv", ""),
            "no header line": self.write("bare.csv", "0,1200,1200,0,0,500\n"),
            "JSON file, not a recording": config,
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
            self.assertIn(expected, self.page_code(path, config)["error"], expected)
        csv = self.files["session"][0]
        cases = {
            "is not a JSON file": self.write("bad.json", "{not json"),
            "does not look like the device's config.json": self.write("other.json", '{"a": 1}'),
            "setting motor_max_speed: 300 does not fit (0 to 255)": self.write("fit.json", '{"motor_max_speed": 300}'),
            "setting motor_max_speed is \"fast\", expected a whole number": self.write("word.json", '{"motor_max_speed": "fast"}'),
            "setting motor_max_speed is 1.5, expected a whole number": self.write("half.json", '{"motor_max_speed": 1.5}'),
        }
        for expected, path in cases.items():
            with self.assertRaises(replay.ReplayError) as theirs:
                replay.load_settings(path, self.info)
            self.assertIn(expected, str(theirs.exception))
            self.assertIn(expected, self.page_code(csv, path)["error"], expected)
        with open(config) as handle:
            wrapped = self.write("wrapped.json", json.dumps({"configList": json.load(handle)}))
        self.assert_same(csv, wrapped, "a saved configList reply")
        partial = self.write("partial.json", json.dumps({"sensitivity_threshold": 500, "motor_max_speed": 200.0, "future": 1}))
        self.assertIn("this firmware version does not know: future", " ".join(self.assert_same(csv, partial, "partial")["notes"]))
        for text in ("x", "5:nothing=1", "5:motor_max_speed=many", "5:wifi_ssid=a"):
            self.assertIn("line 1", self.page_code(csv, config, "--changes", text)["error"], text)

    # ---- the page ----

    def page(self):
        if not hasattr(WebTest, "_page"):
            WebTest._page = web_build.build_page(self.wasm, os.path.join(self.dir, "site"), quiet=True)
        return WebTest._page

    def test_the_page_is_one_file_that_asks_the_network_for_nothing(self):
        with open(self.page(), encoding="utf-8") as handle:
            text = handle.read()
        self.assertEqual(os.listdir(os.path.dirname(self.page())), ["index.html"])
        for word in ("http://", "https://", "//cdn", "fetch(", "XMLHttpRequest", "WebSocket(", "sendBeacon",
                     "EventSource", "localStorage", "sessionStorage", "indexedDB", "document.cookie", "<link", "<img",
                     "<iframe", "@import", "url("):
            self.assertFalse(word in text, "the page contains " + word)
        self.assertTrue("connect-src 'none'" in text)
        self.assertTrue("default-src 'none'" in text)
        self.assertEqual(text.count("<script"), 4)  # three pieces of data, one program
        self.assertFalse(" src=" in text)
        self.assertFalse(self.dir in text)
        self.assertFalse(os.path.expanduser("~") in text)
        self.assertTrue(replay.control_id() in text)
        self.assertTrue("not advice on what the settings should" in text)

    def test_the_checked_in_example_is_what_make_fixture_makes(self):
        # web/example/ is a build input kept in the repository; it must stay reproducible from
        # make_fixture.py (variant "example", fixed seed), and be synthetic.
        csv = os.path.join(self.dir, "fresh.csv")
        config = os.path.join(self.dir, "fresh.json")
        web_build.make_example(csv, config)
        for fresh, kept in ((csv, web_build.EXAMPLE_CSV), (config, web_build.EXAMPLE_CONFIG)):
            with open(fresh, "rb") as a, open(kept, "rb") as b:
                self.assertEqual(a.read(), b.read(), "%s is not what a fresh making gives: run `python3 tools/replay/web/build.py "
                                 "--make-example`" % os.path.relpath(kept, HERE))
        second = os.path.join(self.dir, "fresh2.csv")
        web_build.make_example(second, os.path.join(self.dir, "fresh2.json"))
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
            self.assertEqual(gzip.decompress(base64.b64decode(data["recording"])), handle.read())
        with open(web_build.EXAMPLE_CONFIG, encoding="utf-8") as handle:
            self.assertEqual(data["config"], handle.read())
        self.assertLess(len(data["recording"]) + len(data["config"]), 250 * 1024)

    def test_the_page_works_in_a_browser(self):
        csv, config = self.files["session"]
        rec = replay.load_recording(csv, self.info)
        settings = replay.load_settings(config, self.info)
        stops = len(replay.run_host(self.info, rec, settings).event_rows(("denial",)))
        settings.set("sensitivity_threshold", "300")
        lower = len(replay.run_host(self.info, rec, settings).event_rows(("denial",)))
        self.assertNotEqual(stops, lower)
        # What replay.py says of the orgasm reports in series mode.
        said = subprocess.run([sys.executable, os.path.join(HERE, "replay.py"), "run", csv, config, "--od-mode", "series"],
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
                               web_build.EXAMPLE_CONFIG, "--follow-limit", "--rows", example_rows],
                              capture_output=True, text=True)
        self.assertEqual(done.returncode, 0, done.stderr)
        with open(example_rows) as handle:
            example_stops = sum("denial" in line.split(",")[12].split("|") for line in handle.read().splitlines()[1:])
        self.assertGreaterEqual(example_stops, 4)  # several approaches that end in a stop
        expect = self.write("expect.json", json.dumps({
            "example": {"rows": example_rows, "stops": example_stops},
            "seriesReports": series, "stops": stops, "limit": 300, "stopsAtLimit": lower, "limitChange": self.files["limit-change"],
            "speedChange": self.files["speed-change"], "speedAt": "70:motor_max_speed=250", "old": old,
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
            done = subprocess.run([NODE, os.path.join(TEST, "smoke.js"), self.page(), csv, config, expect],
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
