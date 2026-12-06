#!/usr/bin/env python3
"""Tests of the replay tool, on synthetic recordings (make_fixture.py). No device, no person's data.

    python3 tools/replay/test_replay.py

Needs a C compiler (cc) and Python 3.8 or later. What these recordings share with a real one: they
are written by the firmware's own control code and recording writer, running at microsecond
times with stalls and random cooldowns, so the replay has to work out what a file leaves out.
"""
import argparse
import contextlib
import io
import json
import os
import shutil
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_fixture  # noqa: E402
import replay  # noqa: E402


def run(*argv):
    """replay.py with these arguments: (exit code, stdout, stderr)."""
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        code = replay.main(list(argv))
    return code, out.getvalue(), err.getvalue()


class ReplayTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.mkdtemp(prefix="replay-test-")
        cls.info = replay.Info(replay.build(quiet=True))
        cls.files = {}
        for variant in make_fixture.VARIANTS:
            csv = os.path.join(cls.dir, variant + ".csv")
            config = os.path.join(cls.dir, variant + ".json")
            make_fixture.make(csv, config, variant)
            cls.files[variant] = (csv, config)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.dir)

    def write(self, name, text):
        path = os.path.join(self.dir, name)
        with open(path, "w") as handle:
            handle.write(text)
        return path

    def lines(self, variant="session"):
        with open(self.files[variant][0]) as handle:
            return handle.read().splitlines()

    # ---- the firmware's own tables reach the tool ----

    def test_info_comes_from_the_firmware(self):
        info = self.info
        self.assertEqual(info.columns[0], "millis")
        self.assertEqual(info.columns[-1], "events")
        self.assertIn("mode_auto", info.markers)
        self.assertIn("mark1", info.markers)
        self.assertEqual(info.settings["sensitivity_threshold"][0], "int")
        self.assertEqual(info.settings["od_clench_arousal_boost"][0], "bool")
        for key in ("sensitivity_threshold", "arousal_peak_min_amplitude", "od_sustained_threshold",
                    "cooldown_random_ms", "motor_max_speed", "cal_enabled"):
            self.assertIn(key, info.control_keys)
        self.assertNotIn("wifi_ssid", info.control_keys)

    def test_fixture_has_something_in_it(self):
        rec = replay.load_recording(self.files["session"][0], self.info)
        self.assertGreaterEqual(len(rec.event_rows(("denial",))), 2)
        self.assertGreaterEqual(len(rec.event_rows(("orgasm",))), 1)
        self.assertGreaterEqual(len(rec.event_rows(("edge",))), 2)
        self.assertEqual(len(rec.marks()), 2)
        self.assertEqual([name for _, name in rec.modes()], ["auto", "manual"])
        self.assertTrue(any("gap" in note for note in rec.notes))

    # ---- check ----

    def test_check_passes_on_a_session(self):
        code, out, _ = run("check", *self.files["session"])
        self.assertEqual(code, 0, out)
        self.assertIn("detector state: 0 of", out)
        self.assertIn("PASS: the replay reproduces this recording", out)
        self.assertNotIn("FAIL", out)
        self.assertNotIn("not checked", out)

    def test_check_passes_when_the_recording_starts_late(self):
        for variant in ("late-start", "late-detected"):
            code, out, _ = run("check", *self.files[variant])
            self.assertEqual(code, 0, out)
            self.assertIn("are not checked: the recording begins in the middle of things", out)
            self.assertNotIn("FAIL", out)

    def test_check_passes_with_other_settings_on_the_device(self):
        # The same pressure, recorded by a device set up differently.
        cases = {
            "min-speed-0": {"motor_min_speed": 0},
            "depletion": {"vibration_mode": 2},
            "enhancement": {"vibration_mode": 3},
            "options": {"use_average_values": True, "cal_enabled": True, "cal_clench": 260,
                        "cal_ref_clench": 200, "arousal_early_stop": True,
                        "od_episode_tracking": True, "od_auto_rezero_ms": 30000,
                        "arousal_peak_min_amplitude": 40, "arousal_decay_mode": 1},
            "no-random": {"cooldown_random_ms": 0},
        }
        for name, overrides in cases.items():
            csv = os.path.join(self.dir, name + ".csv")
            config = os.path.join(self.dir, name + ".json")
            make_fixture.make(csv, config, overrides=overrides)
            code, out, _ = run("check", csv, config)
            self.assertEqual(code, 0, name + "\n" + out)
            self.assertNotIn("FAIL", out, name)
            self.assertNotIn("events: 0 recorded", out, name)

    def test_check_fails_with_the_wrong_settings(self):
        csv, config = self.files["session"]
        code, out, _ = run("check", csv, config, "--set", "od_sustained_threshold=120")
        self.assertEqual(code, 1, out)
        self.assertIn("FAIL", out)
        code, out, _ = run("check", csv, config, "--set", "cooldown_delay_ms=6000")
        self.assertEqual(code, 1, out)
        self.assertIn("not possible with cooldown_delay_ms 6000", out)
        code, out, _ = run("check", csv, "defaults")
        self.assertEqual(code, 1, out)

    def test_check_finds_a_limit_set_after_the_recording(self):
        csv, config = self.files["session"]
        code, out, _ = run("check", csv, config, "--set", "sensitivity_threshold=450")
        self.assertEqual(code, 0, out)
        self.assertIn("It is 500 throughout", out)
        self.assertIn("--set sensitivity_threshold=500", out)
        self.assertIn("PASS with the recorded limit", out)

    def test_check_follows_a_limit_changed_during_the_recording(self):
        csv, config = self.files["limit-change"]
        code, out, _ = run("check", csv, config)
        self.assertEqual(code, 0, out)
        self.assertIn("It changes during the recording", out)
        self.assertIn("500 from 0:00.0, 380 from", out)
        self.assertIn("PASS with the recorded limit", out)
        code, out, _ = run("check", csv, config, "--follow-limit")
        self.assertEqual(code, 0, out)
        self.assertIn("PASS: the replay reproduces this recording", out)

    def test_check_points_at_a_motor_setting_changed_during_the_recording(self):
        csv, config = self.files["speed-change"]
        code, out, _ = run("check", csv, config)
        self.assertEqual(code, 1, out)
        self.assertIn("above motor_max_speed 200", out)
        self.assertIn(":motor_max_speed=250", out)
        code, out, _ = run("check", csv, config, "--at", "70:motor_max_speed=250")
        self.assertEqual(code, 0, out)

    # ---- what-if ----

    def outcome(self, variant="session", **changes):
        rec = replay.load_recording(self.files[variant][0], self.info)
        settings = replay.load_settings(self.files[variant][1], self.info)
        for key, value in changes.items():
            settings.set(key, value)
        return replay.Outcome(rec, replay.run_host(self.info, rec, settings))

    def test_unchanged_run_gives_the_recorded_stops(self):
        outcome = self.outcome()
        self.assertEqual(outcome.stops, [row for row, _ in outcome.recorded_stops])
        self.assertEqual(outcome.reports, [row for row, _ in outcome.recorded_reports])

    def test_a_lower_limit_stops_more_and_a_higher_one_less(self):
        base = len(self.outcome().stops)
        self.assertGreater(len(self.outcome(sensitivity_threshold=300).stops), base)
        self.assertLess(len(self.outcome(sensitivity_threshold=900).stops), base)
        self.assertEqual(len(self.outcome(sensitivity_threshold=5000).stops), 0)

    def test_the_random_part_of_cooldowns_gives_a_range_of_stops(self):
        rec = replay.load_recording(self.files["session"][0], self.info)
        settings = replay.load_settings(self.files["session"][1], self.info)
        settings.set("sensitivity_threshold", 300)
        card = argparse.Namespace(jitter="card")
        low, high = replay.stop_range(self.info, rec, settings, [], card)
        stops = len(replay.Outcome(rec, replay.run_host(self.info, rec, settings)).stops)
        self.assertLessEqual(low, high)
        self.assertTrue(low - 1 <= stops <= high + 1, (low, stops, high))
        self.assertIsNone(replay.stop_range(self.info, rec, settings, [], argparse.Namespace(jitter="500")))
        settings.set("cooldown_random_ms", 0)
        self.assertIsNone(replay.stop_range(self.info, rec, settings, [], card))

    def test_run_prints_stops_relative_to_marks_and_events(self):
        csv, config = self.files["session"]
        code, out, _ = run("run", csv, config, "--limit", "350", "--gate", "30", "--boost", "off",
                           "--od-mode", "rhythmic", "--rows", os.path.join(self.dir, "rows.csv"))
        self.assertEqual(code, 0, out)
        self.assertIn("sensitivity_threshold 500 -> 350", out)
        self.assertIn("arousal_peak_min_amplitude 0 -> 30", out)
        self.assertIn("od_clench_arousal_boost 1 -> 0", out)
        self.assertIn("od_mode 0 -> 1", out)
        self.assertIn("nearest mark", out)
        self.assertRegex(out, r"\d+\.\d s (before|after) mark1")
        self.assertRegex(out, r"\d+\.\d s (before|after) denial")
        self.assertIn("Open loop", out)
        with open(os.path.join(self.dir, "rows.csv")) as handle:
            rows = handle.read().splitlines()
        self.assertEqual(len(rows), len(self.lines()))
        self.assertTrue(rows[0].endswith("control,recorded_arousal,recorded_motor,recorded_events"))

    def test_all_auto_asks_what_automatic_mode_would_have_done(self):
        csv, config = self.files["session"]
        code, out, _ = run("run", csv, config, "--all-auto")
        self.assertEqual(code, 0, out)
        self.assertIn("automatic mode for the whole recording", out)

    def test_sweep_gives_one_row_per_value_and_a_table_file(self):
        csv, config = self.files["session"]
        table = os.path.join(self.dir, "sweep.csv")
        code, out, _ = run("sweep", csv, config, "--vary", "sensitivity_threshold=300:700:200",
                           "--vary", "od_clench_arousal_boost=on,off", "--csv", table)
        self.assertEqual(code, 0, out)
        self.assertIn("not advice on what the settings should be", out)
        body = [line for line in out.splitlines() if line[:3] in ("300", "500", "700")]
        self.assertEqual(len(body), 6)
        with open(table) as handle:
            rows = handle.read().splitlines()
        self.assertTrue(rows[0].startswith("sensitivity_threshold,od_clench_arousal_boost,event,time"))
        self.assertTrue(any(",stop," in row for row in rows[1:]))
        self.assertTrue(any(",orgasm_start," in row for row in rows[1:]))

    def test_report_is_one_file_with_nothing_from_the_network(self):
        csv, config = self.files["session"]
        page = os.path.join(self.dir, "report.html")
        code, out, _ = run("report", csv, config, "-o", page)
        self.assertEqual(code, 0, out)
        with open(page) as handle:
            text = handle.read()
        self.assertIn("<svg", text)
        self.assertIn("the replay reproduces this recording", text)
        self.assertNotIn("http://", text)
        self.assertNotIn("https://", text)
        self.assertNotIn(self.dir, text)  # file names only, no folders
        code, out, _ = run("report", csv, config, "--limit", "350", "-o", page)
        self.assertEqual(code, 0, out)

    # ---- files the tool must refuse, and say why ----

    def refused(self, *argv):
        code, out, err = run(*argv)
        self.assertEqual(code, 2, out + err)
        self.assertTrue(err.startswith("replay: "), err)
        self.assertNotIn("Traceback", err)
        return err

    def test_refuses_what_is_not_a_recording(self):
        config = self.files["session"][1]
        self.assertIn("is empty", self.refused("check", self.write("empty.csv", ""), config))
        self.assertIn("no header line", self.refused("check", self.write("bare.csv", "0,1200,1200,0,0,500\n"), config))
        self.assertIn("JSON file", self.refused("check", config, config))
        other = self.write("other.csv", "time,pressure,arousal\n1,2,3\n")
        self.assertIn("expected first line: millis,pressure", self.refused("check", other, config))
        self.assertIn("cannot read", self.refused("check", os.path.join(self.dir, "none.csv"), config))

    def test_refuses_damaged_rows_with_the_line_number(self):
        config = self.files["session"][1]
        lines = self.lines()
        broken = lines[:50] + ["12,13"] + lines[50:]
        self.assertIn("line 51: 2 columns, expected 13",
                      self.refused("check", self.write("short.csv", "\n".join(broken) + "\n"), config))
        broken = lines[:50] + [lines[50].replace(",", ",x", 1)] + lines[51:]
        self.assertIn("line 51", self.refused("check", self.write("text.csv", "\n".join(broken) + "\n"), config))
        broken = lines[:100] + lines[1:100]
        self.assertIn("the time goes backwards",
                      self.refused("check", self.write("joined.csv", "\n".join(broken) + "\n"), config))
        self.assertIn("fewer than two rows",
                      self.refused("check", self.write("one.csv", "\n".join(lines[:2]) + "\n"), config))

    def test_a_cut_last_line_and_windows_line_ends_are_read(self):
        config = self.files["session"][1]
        lines = self.lines()
        cut = "\r\n".join(lines) + "\r\n" + "280123,12"
        code, out, _ = run("check", self.write("cut.csv", cut), config)
        self.assertEqual(code, 0, out)
        self.assertIn("The last line is cut short", out)

    def test_a_first_row_time_below_zero_is_read(self):
        # Some 2.1.1 test builds wrote the first row's time as a wrapped number.
        config = self.files["session"][1]
        lines = self.lines()
        first = lines[1].split(",")
        first[0] = str(2 ** 32 - 30)
        code, out, _ = run("check", self.write("wrap.csv", "\n".join([lines[0], ",".join(first)] + lines[2:]) + "\n"), config)
        self.assertEqual(code, 0, out)
        self.assertIn("a time just below 2^32", out)

    def test_older_formats_need_the_mode_and_check_what_they_have(self):
        config = self.files["session"][1]
        lines = self.lines()
        end = next(k for k, line in enumerate(lines) if "mode_manual" in line)
        for columns, name in ((12, "no events column"), (6, "readings only")):
            old = [",".join(line.split(",")[:columns]) for line in lines[:end]]
            path = self.write("old%d.csv" % columns, "\n".join(old) + "\n")
            self.assertIn("--assume-mode", self.refused("check", path, config))
            code, out, _ = run("check", path, config, "--assume-mode", "auto")
            self.assertEqual(code, 0, out)
            self.assertIn("Older format (%s)" % name, out)
            self.assertIn("events: not in this recording's columns", out)
        self.assertIn("detector: not in this recording's columns", out)

    def test_a_first_row_without_a_mode_is_refused(self):
        config = self.files["session"][1]
        lines = self.lines()
        lines[1] = lines[1].replace("mode_auto", "")
        path = self.write("nomode.csv", "\n".join(lines) + "\n")
        self.assertIn("does not name the mode", self.refused("check", path, config))
        code, out, _ = run("check", path, config, "--assume-mode", "auto")
        self.assertEqual(code, 0, out)

    def test_an_event_of_a_newer_firmware_is_left_out_with_a_note(self):
        config = self.files["session"][1]
        lines = self.lines()
        lines[20] += "something_new"
        code, out, _ = run("check", self.write("newer.csv", "\n".join(lines) + "\n"), config)
        self.assertEqual(code, 0, out)
        self.assertIn("something_new", out)

    def test_settings_files(self):
        csv, config = self.files["session"]
        with open(config) as handle:
            data = json.load(handle)
        self.assertIn("not a JSON file", self.refused("check", csv, csv))
        self.assertIn("does not look like the device's config.json",
                      self.refused("check", csv, self.write("list.json", "[1, 2]")))
        bad = dict(data, sensitivity_threshold="high")
        self.assertIn("setting sensitivity_threshold is \"high\", expected a whole number",
                      self.refused("check", csv, self.write("bad.json", json.dumps(bad))))
        bad = dict(data, motor_max_speed=300)
        self.assertIn("motor_max_speed: 300 does not fit",
                      self.refused("check", csv, self.write("range.json", json.dumps(bad))))
        # Settings missing from an older config.json take the firmware's defaults, and the tool
        # says which.
        older = {k: v for k, v in data.items() if k not in ("od_episode_tracking", "cal_enabled")}
        older["future_setting"] = 1
        code, out, _ = run("check", csv, self.write("older.json", json.dumps(older)))
        self.assertEqual(code, 0, out)
        self.assertIn("no value for 2 setting(s)", out)
        self.assertIn("cal_enabled=0", out)
        self.assertIn("does not know: future_setting", out)
        # A saved WebSocket configList reply is the same list, one level down.
        code, out, _ = run("check", csv, self.write("ws.json", json.dumps({"configList": data})))
        self.assertEqual(code, 0, out)

    def test_options_are_checked_before_anything_runs(self):
        csv, config = self.files["session"]
        self.assertIn("unknown setting \"limit\"", self.refused("run", csv, config, "--set", "limit=5"))
        self.assertIn("did you mean", self.refused("run", csv, config, "--set", "threshold=5"))
        self.assertIn("not a whole number", self.refused("run", csv, config, "--limit", "low"))
        self.assertIn("not on or off", self.refused("run", csv, config, "--boost", "maybe"))
        self.assertIn("one of: auto, rhythmic, sustained", self.refused("run", csv, config, "--od-mode", "x"))
        self.assertIn("plays no part", self.refused("run", csv, config, "--set", "wifi_ssid=x"))
        self.assertIn("first:last:step", self.refused("sweep", csv, config, "--vary", "sensitivity_threshold=a:b"))
        self.assertIn("cannot be set", self.refused("run", csv, config, "--follow-limit", "--limit", "300"))
        self.assertIn("SECONDS:setting=value", self.refused("check", csv, config, "--at", "soon"))
        self.assertIn("'card' or a number", self.refused("run", csv, config, "--jitter", "some"))

    def test_settings_and_version_commands(self):
        code, out, _ = run("settings")
        self.assertEqual(code, 0)
        self.assertIn("sensitivity_threshold", out)
        self.assertNotIn("wifi_key", out)
        code, out, _ = run("version")
        self.assertEqual(code, 0)
        self.assertIn("control code id: " + replay.control_id(), out)


if __name__ == "__main__":
    unittest.main(verbosity=2)
