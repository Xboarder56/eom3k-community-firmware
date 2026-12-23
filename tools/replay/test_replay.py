#!/usr/bin/env python3
"""Tests of the replay tool, on synthetic recordings (make_fixture.py). No device, no person's data.

    python3 tools/replay/test_replay.py

Needs a C compiler (cc) and Python 3.8 or later. What these recordings share with a real one: they
are written by the firmware's own control code and recording writer, running at microsecond
times with stalls and random cooldowns, so the replay has to work out what a file leaves out.
"""
import argparse
import contextlib
import csv
import io
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_damaged  # noqa: E402
import make_fixture  # noqa: E402
import replay  # noqa: E402


def run(*argv):
    """replay.py with these arguments: (exit code, stdout, stderr)."""
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        code = replay.main(list(argv))
    return code, out.getvalue(), err.getvalue()


def make_old(csv, config, variant="session", **more):
    """A recording as firmware before 2.1.3 wrote it, without its settings, and its config.json."""
    make_fixture.make(csv, config, variant, **more)
    with open(csv) as handle:
        text = make_fixture.without_settings(handle.read())
    with open(csv, "w") as handle:
        handle.write(text)


class ReplayTest(unittest.TestCase):
    """The replay itself, on recordings that do not hold their settings: they come from config.json."""

    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.mkdtemp(prefix="replay-test-")
        cls.info = replay.Info(replay.build(quiet=True))
        cls.files = {}
        for variant in make_fixture.VARIANTS:
            csv = os.path.join(cls.dir, variant + ".csv")
            config = os.path.join(cls.dir, variant + ".json")
            make_old(csv, config, variant)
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
            make_old(csv, config, overrides=overrides)
            code, out, _ = run("check", csv, config)
            self.assertEqual(code, 0, name + "\n" + out)
            self.assertNotIn("FAIL", out, name)
            self.assertNotIn("events: 0 recorded", out, name)

    def test_no_cooldown_still_waits_for_the_limit(self):
        # Cooldown Delay and Jitter 0: the motor restarts once arousal is back under the limit, not
        # one control step after the stop.
        csv_path, config = self.files["session"]
        rows_path = os.path.join(self.dir, "no-cooldown.csv")
        code, out, err = run("run", csv_path, config, "--rows", rows_path,
                             "--set", "sensitivity_threshold=120", "--set", "cooldown_delay_ms=0",
                             "--set", "cooldown_random_ms=0", "--set", "motor_ramp_time_s=0")
        self.assertEqual(code, 0, out + err)
        with open(rows_path, newline="") as f:
            rows = list(csv.DictReader(f))
        over = [int(r["arousal"]) > int(r["sensitivity_threshold"]) for r in rows]
        motor = [int(r["motor_speed"]) for r in rows]
        self.assertGreater(sum("denial" in r["events"] for r in rows), 2)
        self.assertGreater(sum(over), 100)
        restarts = [i for i in range(1, len(rows)) if motor[i - 1] == 0 and motor[i] > 0 and over[i]]
        self.assertEqual(restarts, [])

    def test_a_pause_goes_on_through_manual_mode(self):
        # MANUAL (or a stop) and AUTO during a cooldown: the motor stays off for what is left of the
        # pause.
        settings = {"cooldown_delay_ms": 6000, "cooldown_random_ms": 0}

        def record(name, do=()):
            paths = [os.path.join(self.dir, name + end) for end in (".csv", ".json")]
            make_fixture.make(*paths, overrides=settings, do=do)
            with open(paths[0], newline="") as f:
                return paths, list(csv.DictReader(f))

        def restart(rows, after):
            return next(int(r["millis"]) for r in rows
                        if int(r["millis"]) > after and int(r["motor_speed"]) > 0)

        _, rows = record("pause-plain")
        # The pause counts from when arousal is back under the limit: `begun`.
        due = restart(rows, next(int(r["millis"]) for r in rows if "denial" in r["events"]))
        begun = due - 6000
        denials = sum("denial" in r["events"] for r in rows)
        t0 = 20030  # the recording starts here

        for leave in ("manual", "client-stop"):
            paths, rows = record("pause-" + leave, [(t0 + begun + 1000, leave), (t0 + begun + 3000, "auto")])
            back = next(r for r in rows if "mode_auto" in r["events"] and int(r["millis"]) > begun)
            self.assertLess(int(back["millis"]), begun + 3200)
            self.assertLessEqual(abs(restart(rows, begun + 100) - due), 60, leave)
            # Everything after it as before, the next stops too.
            self.assertEqual(sum("denial" in r["events"] for r in rows), denials, leave)
            code, out, _ = run("check", *paths)
            self.assertEqual(code, 0, leave + "\n" + out)

        # Over by the time automatic mode starts again: at once.
        _, rows = record("pause-over", [(t0 + begun + 1000, "manual"), (t0 + begun + 8000, "auto")])
        self.assertLess(restart(rows, begun + 100) - (begun + 8000), 200)
        # A plugin's own start, and automatic mode after a plugin had the motor: at once.
        _, rows = record("pause-plugin", [(t0 + begun + 1000, "manual"), (t0 + begun + 2000, "plugin-auto")])
        self.assertLess(restart(rows, begun + 100) - (begun + 2000), 200)
        for name, do in (("then-manual", [(1500, "plugin"), (2000, "manual"), (2500, "auto")]),
                         ("then-auto", [(1500, "plugin"), (2500, "auto")])):
            _, rows = record("pause-plugin-" + name, [(t0 + begun + at, what) for at, what in do])
            self.assertLess(restart(rows, begun + 2400) - (begun + 2500), 200, name)

    def test_a_recording_of_a_firmware_that_dropped_the_pause_still_passes(self):
        # 1.3.0 to 2.1.2 restarted the motor at once: what plugin-auto does.
        paths = [os.path.join(self.dir, "pause-dropped" + end) for end in (".csv", ".json")]
        with open(self.files["session"][0], newline="") as f:
            stop = next(int(r["millis"]) for r in csv.DictReader(f) if "denial" in r["events"])
        make_fixture.make(*paths, do=[(20030 + stop + 500, "manual"), (20030 + stop + 1000, "plugin-auto")])
        code, out, _ = run("check", *paths)
        self.assertEqual(code, 0, out)

    def test_clench_boost_ends_when_the_resting_pressure_stays_up(self):
        # Air is added at 106 s, between squeezes: the pressure stays 330 counts up. In every detection mode Clench Boost
        # ends once that "clench" has lasted Sustained Fallback, and the motor runs again. The
        # modes without the long-clench rule used to keep it off for good.
        lines = self.lines()
        first = int(lines[1].split(",")[0])
        out = [lines[0]]
        for line in lines[1:]:
            fields = line.split(",")
            if int(fields[0]) - first >= 106000:
                fields[1], fields[2] = str(int(fields[1]) + 330), str(int(fields[2]) + 330)
            out.append(",".join(fields))
        path = self.write("air-added.csv", "\n".join(out) + "\n")
        for mode in ("0", "1", "2", "3"):
            rows_path = os.path.join(self.dir, "air-added-%s.csv" % mode)
            code, text, err = run("run", path, self.files["session"][1], "--rows", rows_path,
                                  "--set", "sensitivity_threshold=170", "--set", "od_mode=" + mode)
            self.assertEqual(code, 0, text + err)
            with open(rows_path, newline="") as f:
                rows = list(csv.DictReader(f))
            # 16 to 23 s later, before the next squeeze: no clench, no boost, the motor on.
            late = [r for r in rows if 122000 <= int(r["millis"]) - first < 129000]
            self.assertGreater(len(late), 200)
            self.assertTrue(all(int(r["motor_speed"]) > 0 for r in late), "od_mode " + mode)
            self.assertFalse(any("orgasm" in r["events"] for r in late), "od_mode " + mode)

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

    def test_follow_limit_with_limit_scaling_gives_the_recorded_limit(self):
        # Limit Scaling at x1.5: no saved limit scales to 499 or 379 (498, 500 and 378, 380 do),
        # so a few counts go into the offset. The limit in use is still the recorded one on
        # every row, with and without Limit Floor (at 100 % only a raising remainder fits).
        csv, config = self.files["limit-change"]
        lines = self.lines("limit-change")
        out = [lines[0]]
        for line in lines[1:]:
            fields = line.split(",")
            fields[5] = {"500": "499", "380": "379"}[fields[5]]
            out.append(",".join(fields))
        path = self.write("limit-change-odd.csv", "\n".join(out) + "\n")
        rec = replay.load_recording(path, self.info)
        self.assertEqual(sorted(set(rec.threshold)), [379, 499])
        for floor in (0, 100):
            settings = replay.load_settings(config, self.info)
            settings.set("cal_enabled", True)
            settings.set("cal_clench", 300)
            settings.set("cal_ref_clench", 200)
            settings.set("arousal_limit_floor_percent", floor)
            res = replay.run_host(self.info, rec, settings, ["--follow-limit=1"])
            self.assertEqual(res.threshold, rec.threshold, "floor %d" % floor)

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

    def test_a_lasting_sensor_fault_stops_the_motor_and_nothing_restarts(self):
        # Rows marked sensor_fault reach the control code as the HAL's fault value
        # (util/pressure_fault.h). Faults lasting 300 ms in automatic mode stop the motor through
        # the stop path; the readings coming back later restart nothing.
        settings = replay.load_settings(self.files["session"][1], self.info)
        lines = self.lines()
        base_rec = replay.load_recording(self.files["session"][0], self.info)
        base = replay.run_host(self.info, base_rec, settings)
        rows = len(base.motor)
        start = next(i for i in range(rows // 3, rows - 200)
                     if all(m > 0 for m in base.motor[i:i + 60])
                     and not any(n in replay.MODES for e in base_rec.events[i:i + 200] for n in e))
        t0 = base_rec.ms[start]
        end = start
        while base_rec.ms[end] - t0 < 1000:
            end += 1
        for i in range(start, end):  # rows i -> line i + 1 (the header is line 0)
            fields = lines[i + 1].split(",")
            fields[12] = "|".join([n for n in fields[12].split("|") if n] + ["sensor_fault"])
            lines[i + 1] = ",".join(fields)
        path = self.write("sensor_fault.csv", "\n".join(lines) + "\n")
        rec = replay.load_recording(path, self.info)
        self.assertIn(("sensor_fault",), rec.events[start:start + 1])
        res = replay.run_host(self.info, rec, settings)

        # Identical before the fault.
        self.assertEqual(res.motor[:start], base.motor[:start])
        self.assertEqual(res.arousal[:start], base.arousal[:start])
        # The first faulted readings are only skipped: the motor runs on, arousal only decays.
        trip = next(i for i in range(start, end) if rec.ms[i] - t0 >= 300 and i - start >= 2)
        self.assertGreater(res.motor[trip - 1], 0)
        for i in range(start + 1, end):
            self.assertLessEqual(res.arousal[i], res.arousal[i - 1])
        # Stopped at 300 ms, and off from there on: during the fault and after the readings are
        # back (up to the recording's next mode change, which a replay takes as a user's start).
        stop_end = next((i for i in range(end, rows) if any(n in replay.MODES for n in rec.events[i])), rows)
        self.assertEqual(res.motor[trip:stop_end], [0] * (stop_end - trip))
        self.assertGreater(stop_end - end, 50)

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

    def test_the_host_leaves_out_an_unknown_event_with_a_warning(self):
        # replay.py leaves unknown events out before the host sees them; the host, given one
        # directly (another front end, an older replay.py), leaves it out too and counts it.
        settings = replay.load_settings(self.files["session"][1], self.info)
        lines = self.lines()
        command = [self.info.binary, "replay", "--card=-"]
        command += ["%s=%s" % item for item in settings.values.items()]
        plain = subprocess.run(command, input="\n".join(lines) + "\n", capture_output=True, text=True)
        self.assertEqual(plain.returncode, 0, plain.stderr)
        for k in (20, 21):
            fields = lines[k].split(",")
            fields[12] = "|".join([n for n in fields[12].split("|") if n] + ["something_new"])
            lines[k] = ",".join(fields)
        newer = subprocess.run(command, input="\n".join(lines) + "\n", capture_output=True, text=True)
        self.assertEqual(newer.returncode, 0, newer.stderr)
        self.assertEqual(newer.stdout, plain.stdout)
        self.assertIn('2 unknown event(s) left out, the first "something_new" on row 21',
                      newer.stderr)

    def test_record_marks_a_trace_fault_sensor_fault(self):
        # "fault" in a trace is a step without a reading: the recording marks it sensor_fault, as
        # the device's recording does, and keeps the last good pressure.
        trace = [500] * 3000
        for ms in range(1500, 1560):
            trace[ms] = "fault"
        trace_path = self.write("fault.trace", "\n".join(str(v) for v in trace) + "\n")
        out_path = os.path.join(self.dir, "fault-record.csv")
        done = subprocess.run([self.info.binary, "record", "--trace=" + trace_path,
                               "--out=" + out_path, "--do=0:record"],
                              capture_output=True, text=True)
        self.assertEqual(done.returncode, 0, done.stderr)
        with open(out_path) as handle:
            rows = [line.split(",") for line in handle.read().splitlines()[1:]]
        faulted = [row for row in rows if "sensor_fault" in row[12].split("|")]
        self.assertTrue(faulted)
        self.assertTrue(all(1500 <= int(row[0]) < 1560 + 30 for row in faulted))
        self.assertTrue(all(int(row[1]) == 500 for row in faulted))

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


class RecordedSettingsTest(unittest.TestCase):
    """Recordings that hold their settings (2.1.3, include/util/recording_settings.h): no config.json."""

    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.mkdtemp(prefix="replay-settings-test-")
        cls.info = replay.Info(replay.build(quiet=True))
        cls.files = {}
        for variant in ("session", "limit-change", "speed-change"):
            csv_path = os.path.join(cls.dir, variant + ".csv")
            config = os.path.join(cls.dir, variant + ".json")
            make_fixture.make(csv_path, config, variant)
            with open(csv_path) as handle:
                text = handle.read()
            cls.files[variant] = (csv_path, config, text)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.dir)

    def write(self, name, text):
        path = os.path.join(self.dir, name)
        with open(path, "w") as handle:
            handle.write(text)
        return path

    def old(self, variant):
        return self.write(variant + "-old.csv", make_fixture.without_settings(self.files[variant][2]))

    def rows(self, *argv):
        """The replayed rows of `run`, as text."""
        path = os.path.join(self.dir, "rows.csv")
        code, out, err = run("run", *argv, "--rows", path)
        self.assertEqual(code, 0, out + err)
        with open(path) as handle:
            return handle.read()

    # ---- the firmware's list ----

    def recorded_keys(self):
        out = subprocess.run([self.info.binary, "info"], capture_output=True, text=True).stdout
        return [line.split()[1] for line in out.splitlines() if line.startswith("recorded ")]

    def test_every_setting_the_control_code_reads_is_recorded(self):
        recorded = self.recorded_keys()
        self.assertGreater(len(self.info.control_keys), 40)
        missing = [key for key in self.info.control_keys if key not in recorded]
        self.assertEqual(missing, [], "the control code reads these: add them to RECORDING_SETTINGS "
                                      "(include/util/recording_settings.h)")
        for key in recorded:
            self.assertIn(self.info.settings[key][0], ("int", "bool", "enum"), key)

    def test_a_text_setting_cannot_be_recorded(self):
        # Not a matter of care: the compiler refuses it, whichever way the text is stored.
        def compiles(field):
            source = self.write("one_setting.c", '#include "util/recording_settings.h"\n'
                                "int size = REC_SETTING_SIZE(%s);\n" % field)
            command = [os.environ.get("CC", "cc"), "-std=gnu11", "-w", "-fsyntax-only"]
            command += ["-I" + os.path.join(replay.ROOT, include) for include in replay.INCLUDES]
            return subprocess.run(command + [source], capture_output=True).returncode == 0
        for field in ("od_mode", "motor_max_speed", "cal_enabled"):
            self.assertTrue(compiles(field), field)
        texts = [key for key, spec in self.info.settings.items() if spec[0] == "string"]
        self.assertIn("wifi_key", texts)
        self.assertIn("remote_update_url", texts)
        for field in texts:
            self.assertFalse(compiles(field), field)

    # ---- the format ----

    def test_the_file_stays_a_recording_for_a_reader_that_does_not_know_the_names(self):
        for variant, (_, _, text) in self.files.items():
            lines = text.splitlines()
            self.assertEqual(lines[0], self.info.header, variant)
            self.assertTrue(all(line.count(",") == 12 for line in lines), variant)
            self.assertLess(max(len(line.split(",")[12]) for line in lines), 201)
            self.assertTrue(lines[1].split(",")[12].startswith(
                "mode_auto|settings=%d|set:" % len(self.recorded_keys())))

    # ---- replays ----

    def test_a_recording_alone_replays_as_with_its_config_json(self):
        what_if = (["--limit", "350", "--gate", "30"], ["--set", "od_mode=1", "--boost", "off"], ["--all-auto"], [])
        for options in what_if:
            self.assertEqual(self.rows(self.files["session"][0], *options),
                             self.rows(self.old("session"), self.files["session"][1], *options), options)
        code, out, _ = run("check", self.files["session"][0])
        self.assertEqual(code, 0, out)
        self.assertIn("Settings: in the recording\n", out)
        self.assertNotIn("config.json", out)
        rec = replay.load_recording(self.files["session"][0], self.info)
        self.assertTrue(rec.settings.whole())
        self.assertEqual(rec.settings.changes, [])
        own = replay.load_settings(None, self.info, rec)
        config = replay.load_settings(self.files["session"][1], self.info)
        self.assertEqual({key: own.get(key) for key in self.info.control_keys},
                         {key: config.get(key) for key in self.info.control_keys})
        code, out, err = run("sweep", self.files["session"][0], "--vary", "sensitivity_threshold=400,500")
        self.assertEqual(code, 0, out + err)
        page = os.path.join(self.dir, "report.html")
        code, out, err = run("report", self.files["session"][0], "-o", page)
        self.assertEqual(code, 0, out + err)

    def test_a_change_during_the_recording_is_replayed_at_its_row(self):
        for variant, key, value in (("speed-change", "motor_max_speed", "250"),
                                    ("limit-change", "sensitivity_threshold", "380")):
            csv_path, config, text = self.files[variant]
            code, out, _ = run("check", csv_path)
            self.assertEqual(code, 0, out)
            self.assertIn("PASS: the replay reproduces", out)
            self.assertIn("changed during the recording: %s=%s from" % (key, value), out)
            rec = replay.load_recording(csv_path, self.info)
            [(row, changed, new)] = rec.settings.changes
            self.assertEqual((changed, new), (key, value))
            # The same as an old recording with the change given by hand, at that row's time.
            told = "%.3f:%s=%s" % (rec.ms[row] / 1000.0, key, value)
            self.assertEqual(self.rows(csv_path), self.rows(self.old(variant), config, "--at", told))
            # One that is varied stays as set for the whole recording.
            fixed = self.rows(csv_path, "--set", key + "=200")
            self.assertEqual(fixed, self.rows(self.old(variant), config, "--set", key + "=200"))
            self.assertNotEqual(fixed, self.rows(csv_path))
            # Another one that is varied leaves the change in.
            self.assertEqual(self.rows(csv_path, "--gate", "30"),
                             self.rows(self.old(variant), config, "--gate", "30", "--at", told))

    def test_a_cooldown_setting_changed_during_the_recording_passes_the_check(self):
        # The random part a cooldown may have had is that of its own time.
        csv_path = os.path.join(self.dir, "cooldown.csv")
        make_fixture.make(csv_path, None, overrides={"cooldown_random_ms": 100, "cooldown_delay_ms": 500},
                          do=[(130000, "set:cooldown_random_ms:9000"), (130000, "set:cooldown_delay_ms:4000")])
        rec = replay.load_recording(csv_path, self.info)
        self.assertEqual([key for _, key, _ in rec.settings.changes], ["cooldown_delay_ms", "cooldown_random_ms"])
        code, out, _ = run("check", csv_path)
        self.assertEqual(code, 0, out)

    def test_many_changes_at_once_and_many_in_a_row(self):
        # A client that sends every setting (more than one row holds), and a knob turned for a while.
        do = [(60000 + 40 * k, "set:sensitivity_threshold:%d" % (500 - k)) for k in range(80)]
        do += [(100000, "set:%s:%d" % (key, value)) for key, value in (
            ("motor_max_speed", 180), ("motor_min_speed", 20), ("motor_ramp_time_s", 10),
            ("arousal_decay_rate", 70), ("od_sustained_threshold", 180), ("od_peak_min_amplitude", 50),
            ("od_rhythmic_min_peaks", 3), ("od_recovery_ms", 2000), ("arousal_peak_min_amplitude", 30))]
        csv_path = os.path.join(self.dir, "many.csv")
        make_fixture.make(csv_path, None, do=do)
        rec = replay.load_recording(csv_path, self.info)
        # (Two changes of one setting while the device was busy are one: only the newer counted.)
        self.assertGreater(len(rec.settings.changes), 75)
        self.assertEqual([text for _, key, text in rec.settings.changes if key == "sensitivity_threshold"][-1], "421")
        self.assertEqual(len(set(key for _, key, _ in rec.settings.changes)), 10)
        self.assertEqual(rec.notes, replay.load_recording(csv_path, self.info, strict=False).notes)
        code, out, _ = run("check", csv_path)
        self.assertEqual(code, 0, out)

    # ---- files that do not say everything ----

    def test_an_older_recording_opens_with_the_defaults_and_one_line(self):
        old = self.old("session")
        for config in ([], ["defaults"]):
            code, out, err = run("run", old, *config)
            self.assertEqual(code, 0, out + err)
            self.assertEqual(out.count("made before 2.1.3: it does not hold its settings"), 1)
            self.assertIn("Settings: the firmware's defaults", out)
        code, out, _ = run("check", old, self.files["session"][1])
        self.assertEqual(code, 0, out)
        self.assertNotIn("2.1.3:", out)

    def test_a_recording_cut_short_takes_the_rest_from_config_json_or_the_defaults(self):
        csv_path, config, text = self.files["session"]
        lines = text.splitlines()
        whole = replay.load_recording(csv_path, self.info).settings
        # Three rows only.
        short = self.write("short.csv", "\n".join(lines[:4]) + "\n")
        rec = replay.load_recording(short, self.info)
        self.assertFalse(rec.settings.whole())
        self.assertEqual(rec.settings.expected, whole.expected)
        self.assertTrue(0 < rec.settings.listed < whole.listed)
        code, out, err = run("run", short)
        self.assertEqual(code, 0, out + err)
        self.assertIn("holds only %d of the %d of its settings" % (rec.settings.listed, whole.expected), out)
        # The rest of the list lost in a longer file, with and without its config.json.
        holes = [line if k not in (3, 4) else make_fixture.without_settings(line + "\n").strip()
                 for k, line in enumerate(lines)]
        path = self.write("holes.csv", "\n".join(holes) + "\n")
        rec = replay.load_recording(path, self.info)
        self.assertFalse(rec.settings.whole())
        self.assertEqual(self.rows(path, config), self.rows(csv_path))
        code, out, _ = run("check", path, config)
        self.assertEqual(code, 0, out)
        self.assertIn("Settings: in the recording, the rest from ", out)

    def test_a_change_is_not_taken_for_a_lost_value_of_the_start(self):
        # The row of the list with motor_max_speed is damaged: its later change stays a change.
        _, _, text = self.files["speed-change"]
        lines = text.splitlines()
        self.assertIn("set:motor_max_speed=200", lines[1])
        lines[1] = lines[1].replace("|set:motor_max_speed=200", "")
        rec = replay.load_recording(self.write("lost.csv", "\n".join(lines) + "\n"), self.info)
        self.assertNotIn("motor_max_speed", rec.settings.start)
        self.assertEqual([change[1:] for change in rec.settings.changes], [("motor_max_speed", "250")])
        self.assertFalse(rec.settings.whole())

    def test_the_recording_wins_over_a_config_json_that_differs(self):
        csv_path, config, _ = self.files["session"]
        with open(config) as handle:
            data = json.load(handle)
        data.update(sensitivity_threshold=300, od_clench_arousal_boost=False)
        code, out, _ = run("check", csv_path, self.write("differs.json", json.dumps(data)))
        self.assertEqual(code, 0, out)
        self.assertIn("config.json differs from the recording in 2 setting(s): sensitivity_threshold, "
                      "od_clench_arousal_boost. The recording's own are used.", out)
        code, out, _ = run("check", csv_path, config)
        self.assertNotIn("differs", out)

    def test_names_that_are_wrong_or_unknown_do_no_harm(self):
        csv_path, _, text = self.files["session"]
        clean = replay.load_recording(csv_path, self.info)
        lines = text.splitlines()
        lines[3000] += "|".join(["set:motor_max_speed=999", "set:motor_max_speed=", "set:motor_max_speed=fast",
                                 "set:cal_enabled=2", "set:=5", "set:wifi_ssid=5", "set:wifi_key=secret", "set:",
                                 "set:od_mode=1.5", "set:a b=1", "plugin:smart-lock=0.2.0", "plugin:odd="])
        count = clean.settings.expected
        lines[1] = lines[1].replace("settings=%d" % count, "settings=%d" % (count + 1))
        lines[2] += "|set:future_setting=7"
        path = self.write("odd.csv", "\n".join(lines) + "\n")
        for strict in (True, False):
            rec = replay.load_recording(path, self.info, strict=strict)
            self.assertEqual(rec.text, clean.text)
            self.assertEqual(rec.settings.start, clean.settings.start)
            self.assertTrue(rec.settings.whole())
            self.assertEqual(rec.settings.plugins, ["smart-lock 0.2.0", "odd"])
            self.assertEqual(rec.settings.unknown, {"future_setting"})
            self.assertEqual(rec.notes, clean.notes)
        code, out, _ = run("run", path)
        self.assertEqual(code, 0, out)
        self.assertIn("does not know: future_setting", out)
        self.assertIn("Plugins loaded: smart-lock 0.2.0, odd", out)
        self.assertNotIn("secret", out)

    def test_damaged_files_with_settings_are_read_as_those_without(self):
        text = self.files["session"][2]
        settings = {}
        for name, (data, expected) in sorted(make_damaged.cases(text).items()):
            if "error" in expected:
                continue
            with self.subTest(name):
                path = os.path.join(self.dir, "damaged-" + name + ".csv")
                with open(path, "wb") as handle:
                    handle.write(data)
                rec = replay.load_recording(path, self.info, expected.get("assume"), strict=False)
                self.assertEqual(len(rec), expected["rows"])
                self.assertEqual([seg.why for seg in rec.segments], expected["segments"])
                self.assertEqual({key: value[0] for key, value in rec.repairs.items()}, expected["repairs"])
                if rec.kind != "full":
                    self.assertEqual(rec.settings.start, {})
                    continue
                self.assertTrue(rec.settings.whole())
                own = replay.load_settings(None, self.info, rec)
                settings[name] = own.values
                check = replay.compare(rec, replay.run_host(self.info, rec, own), own)
                self.assertTrue(check.ok, "\n".join(check.lines))
        self.assertEqual(len(set(json.dumps(values, sort_keys=True) for values in settings.values())), 1)

    def test_each_part_of_a_file_has_the_settings_in_force_there(self):
        # A change before a break holds after it; another recording appended brings its own settings.
        changed, _, text = self.files["speed-change"]
        lines = text.splitlines()
        rec = replay.load_recording(changed, self.info)
        row = rec.settings.changes[0][0]
        gap = [lines[0]] + lines[1:row + 1500]
        for line in lines[row + 1500:]:
            fields = line.split(",")
            fields[0] = str(int(fields[0]) + 20000)
            gap.append(",".join(fields))
        other = os.path.join(self.dir, "other.csv")
        make_fixture.make(other, None, overrides={"motor_max_speed": 120, "sensitivity_threshold": 450})
        with open(other) as handle:
            appended = lines + handle.read().splitlines()
        for name, content, whys in (("gap", gap, ["start", "gap"]), ("appended", appended, ["start", "appended"])):
            rec = replay.load_recording(self.write(name + ".csv", "\n".join(content) + "\n"), self.info, strict=False)
            self.assertEqual([seg.why for seg in rec.segments], whys)
            settings = replay.load_settings(None, self.info, rec)
            check = replay.compare(rec, replay.run_host(self.info, rec, settings), settings)
            self.assertTrue(check.ok, name + "\n" + "\n".join(check.lines))


class TolerantTest(unittest.TestCase):
    """The reading with repairs (tolerant.py): run, sweep, report and the page read a damaged file."""

    @classmethod
    def setUpClass(cls):
        cls.dir = tempfile.mkdtemp(prefix="replay-tolerant-test-")
        cls.info = replay.Info(replay.build(quiet=True))
        cls.csv = os.path.join(cls.dir, "session.csv")
        cls.config = os.path.join(cls.dir, "session.json")
        make_old(cls.csv, cls.config)
        with open(cls.csv) as handle:
            cls.cases = make_damaged.cases(handle.read())
        cls.paths = {}
        for name, (data, _) in cls.cases.items():
            cls.paths[name] = os.path.join(cls.dir, name + ".csv")
            with open(cls.paths[name], "wb") as handle:
                handle.write(data)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.dir)

    def load(self, name, strict=False):
        return replay.load_recording(self.paths[name], self.info, self.cases[name][1].get("assume"), strict=strict)

    def rows(self, rec, first, end):
        return [(rec.ms[i], rec.pressure[i], rec.avg[i], rec.arousal[i], rec.motor[i], rec.threshold[i])
                for i in range(first, end)]

    def test_each_kind_of_damage_is_repaired_skipped_or_refused_as_expected(self):
        for name, (_, expected) in sorted(self.cases.items()):
            with self.subTest(name):
                if "error" in expected:
                    with self.assertRaises(replay.ReplayError) as caught:
                        self.load(name)
                    self.assertIn(expected["error"], str(caught.exception))
                    continue
                rec = self.load(name)
                self.assertEqual(len(rec), expected["rows"])
                self.assertEqual([seg.why for seg in rec.segments], expected["segments"])
                self.assertEqual({key: value[0] for key, value in rec.repairs.items()}, expected["repairs"])
                if expected.get("note"):
                    self.assertIn(expected["note"], " ".join(rec.notes))
                self.assertEqual(rec.segments[0].first, 0)
                self.assertEqual(rec.segments[-1].end, len(rec))
                self.assertTrue(all(a.end == b.first for a, b in zip(rec.segments, rec.segments[1:])))
                self.assertTrue(all(a < b for a, b in zip(rec.ms, rec.ms[1:])), "the shown time is not rising")

    def test_a_clean_file_reads_the_same_with_and_without_repairs(self):
        for variant in make_fixture.VARIANTS:
            with self.subTest(variant):
                csv = os.path.join(self.dir, "clean-" + variant + ".csv")
                config = os.path.join(self.dir, "clean-" + variant + ".json")
                (make_fixture.make if variant == "session" else make_old)(csv, config, variant)
                strict = replay.load_recording(csv, self.info)
                tolerant = replay.load_recording(csv, self.info, strict=False)
                self.assertEqual(tolerant.text, strict.text)
                self.assertEqual(tolerant.ms, strict.ms)
                self.assertEqual(tolerant.events, strict.events)
                self.assertEqual(tolerant.notes, strict.notes)
                self.assertEqual(tolerant.repairs, {})
                self.assertEqual(len(tolerant.segments), 1)
                settings = replay.load_settings(config, self.info)
                for rec in (strict, tolerant):
                    rec.result = replay.run_host(self.info, rec, settings)
                    rec.check = replay.compare(rec, rec.result, settings).lines
                self.assertEqual(tolerant.result.events, strict.result.events)
                self.assertEqual(tolerant.result.arousal, strict.result.arousal)
                self.assertEqual(tolerant.check, strict.check)
                code_strict, out_strict, _ = run("run", csv, config, "--strict")
                code, out, _ = run("run", csv, config)
                self.assertEqual((code, out), (code_strict, out_strict))
                self.assertNotIn("Read with repairs", out)

    def test_the_rows_kept_are_the_rows_of_the_undamaged_file(self):
        clean = replay.load_recording(self.csv, self.info)
        for name in ("empty", "crlf_bom", "duplicate", "header_only", "cut"):
            with self.subTest(name):
                rec = self.load(name)
                self.assertEqual(self.rows(rec, 0, len(rec)), self.rows(clean, 0, len(rec)))

    def test_each_part_after_a_restart_is_replayed_from_a_fresh_start(self):
        settings = replay.load_settings(self.config, self.info)
        rec = self.load("restart")
        self.assertEqual(rec.segments[1].label(), "device restarted")
        res = replay.run_host(self.info, rec, settings)
        self.assertEqual(len(res.arousal), len(rec))
        # The second part replayed alone, as its own file: the same rows.
        cut = rec.segments[1].first
        with open(self.paths["restart"]) as handle:
            lines = handle.read().splitlines()
        alone = os.path.join(self.dir, "second-part.csv")
        first = lines[cut + 1].split(",")
        first[-1] = "mode_auto"
        with open(alone, "w") as handle:
            handle.write("\n".join([lines[0], ",".join(first)] + lines[cut + 2:]) + "\n")
        part = replay.load_recording(alone, self.info)
        own = replay.run_host(self.info, part, settings)
        self.assertEqual(res.arousal[cut:], own.arousal)
        self.assertEqual(res.events[cut:], own.events)
        self.assertEqual(res.motor[cut:], own.motor)
        # And the first part as the undamaged file gives it.
        whole = replay.run_host(self.info, replay.load_recording(self.csv, self.info), settings)
        self.assertEqual(res.arousal[:cut], whole.arousal[:cut])
        self.assertEqual(res.events[:cut], whole.events[:cut])

    def test_the_check_holds_on_a_damaged_file_read_with_repairs(self):
        settings = replay.load_settings(self.config, self.info)
        for name in ("empty", "cut", "nul", "duplicate", "restart", "gap", "appended", "combined", "crlf_bom"):
            with self.subTest(name):
                rec = self.load(name)
                check = replay.compare(rec, replay.run_host(self.info, rec, settings), settings)
                self.assertTrue(check.ok, "\n".join(check.lines))

    def test_run_says_what_was_repaired_and_strict_refuses(self):
        code, out, err = run("run", self.paths["combined"], self.config)
        self.assertEqual(code, 0, out + err)
        self.assertIn("Read with repairs: %d rows read" % self.cases["combined"][1]["rows"], out)
        self.assertIn("skipped 50: a repeat of an earlier row (lines 1054, 1055", out)
        self.assertIn("lines ", out)
        self.assertIn("device restarted", out)
        self.assertIn("gap 20 s", out)
        self.assertIn("another recording appended", out)
        self.assertIn("Less reliable near a break", out)
        code, out, err = run("run", self.paths["fields"], self.config, "--strict")
        self.assertEqual(code, 2)
        self.assertIn("line 52", err)
        code, out, err = run("check", self.paths["fields"], self.config)
        self.assertEqual(code, 2)
        self.assertIn("reads a file strictly", err)
        for command in (("sweep", "--vary", "sensitivity_threshold=400:600:100"), ("run", "--limit", "400")):
            code, out, err = run(command[0], self.paths["restart"], self.config, *command[1:])
            self.assertEqual(code, 0, out + err)
            self.assertIn("Read with repairs", out)

    def test_the_report_draws_the_breaks(self):
        page = os.path.join(self.dir, "report.html")
        code, out, err = run("report", self.paths["combined"], self.config, "-o", page)
        self.assertEqual(code, 0, out + err)
        with open(page) as handle:
            text = handle.read()
        self.assertIn('fill="url(#hatch)"', text)
        self.assertIn("device restarted", text)
        self.assertIn("Less reliable near a break", text)

    def test_hostile_files_are_refused_quickly(self):
        big = os.path.join(self.dir, "big.csv")
        with open(big, "wb") as handle:
            handle.truncate(replay.MAX_FILE_BYTES + 1)
        code, _, err = run("run", big, self.config)
        self.assertEqual(code, 2)
        self.assertIn("larger than any recording", err)
        self.assertNotIn("Traceback", err)
        for name in ("binary", "commas", "one_line", "header_then_line", "nul_only", "json", "empty_file"):
            code, _, err = run("run", self.paths[name], self.config)
            self.assertEqual(code, 2, name)
            self.assertNotIn("Traceback", err)

    def test_the_firmware_named_in_the_first_row_is_not_an_event(self):
        clean = replay.load_recording(self.csv, self.info)
        with open(self.csv) as handle:
            lines = handle.read().splitlines()
        own = replay.firmware_version()
        for version, noted in (("2.1.1-dev.17+core", True), (own, False)):
            marked = list(lines)
            marked[1] += "|recording_start=" + version
            path = os.path.join(self.dir, "versioned.csv")
            with open(path, "w") as handle:
                handle.write("\n".join(marked) + "\n")
            for strict in (True, False):
                with self.subTest(version=version, strict=strict):
                    rec = replay.load_recording(path, self.info, strict=strict)
                    self.assertEqual(rec.recorded_version, version)
                    self.assertEqual(rec.text, clean.text)
                    self.assertEqual(rec.events, clean.events)
                    self.assertEqual(rec.notes, clean.notes)  # neither "unknown" nor "newer firmware"
                    note = replay.version_note(rec, own)
                    if noted:
                        self.assertEqual(note, "Recorded with firmware %s; this replay runs %s. Results may "
                                               "differ." % (version, own))
                    else:
                        self.assertIsNone(note)
            code, out, err = run("run", path, self.config)
            self.assertEqual(code, 0, out + err)
            self.assertEqual("Recorded with firmware" in out, noted)
            self.assertNotIn("does not know", out)
        # "series" (2.1.1-dev.17: a report of the series rule) is a known name, never "unknown".
        marked = list(lines)
        marked[40] += "series" if marked[40].endswith(",") else "|series"
        path = os.path.join(self.dir, "series.csv")
        with open(path, "w") as handle:
            handle.write("\n".join(marked) + "\n")
        for strict in (True, False):
            self.assertEqual(replay.load_recording(path, self.info, strict=strict).notes, clean.notes)
        self.assertIsNone(clean.recorded_version)
        self.assertIsNone(replay.version_note(clean, own))
        code, out, _ = run("run", self.csv, self.config)
        self.assertNotIn("Recorded with firmware", out)

    def test_an_older_format_with_damage_still_asks_for_the_mode(self):
        code, _, err = run("run", self.paths["stock21"], self.config)
        self.assertEqual(code, 2)
        self.assertIn("--assume-mode", err)
        code, out, err = run("run", self.paths["stock21"], self.config, "--assume-mode", "auto")
        self.assertEqual(code, 0, out + err)


if __name__ == "__main__":
    unittest.main(verbosity=2)
