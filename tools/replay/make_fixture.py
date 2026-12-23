#!/usr/bin/env python3
"""Make a synthetic recording to try the replay tool on, and for its tests.

    python3 tools/replay/make_fixture.py demo.csv

The pressure is made up here: a resting level with a little noise and drift, single squeezes,
two long holds, a train of quick squeezes, and a series of contractions that get slower and
weaker. No number in it comes from a person. The recording is then written by the firmware's own
control code and recording writer (`replay-host record`), running as the device does: steps
about 28.8 ms apart, a stall every 15 seconds as a save to the card gives, and a random part in
every cooldown. So the file has what a real one has (its settings too), and lacks what a real one
lacks. Only recording_start is left out: the same file comes out of every version that records the
same. A second name writes the pretend device's config.json as well, for a recording whose settings
were taken out (without_settings), as one made before 2.1.3.

Variants (--variant):
  session       automatic mode with the recording started one step after it, as Auto CSV Record
                does (default)
  late-start    the recording is started by hand in the middle of the train of squeezes, with
                the motor stopped
  late-detected the recording is started by hand during the series of contractions, after the
                detector has reported it
  limit-change  the Arousal Limit is lowered during the recording
  speed-change  motor_max_speed is raised during the recording
  example       the recording the web page offers as its example (web/example/): about ten
                minutes of automatic mode, five approaches that end in a stop, a cooldown after
                each, the Arousal Limit lowered once, and the contractions at the end
"""
import argparse
import json
import math
import os
import random
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import replay  # noqa: E402


def config_file_version():
    """$version of a config.json saved by this firmware (SYSTEM_CONFIG_FILE_VERSION)."""
    with open(os.path.join(replay.ROOT, "include", "config.h")) as handle:
        found = re.search(r"^#define SYSTEM_CONFIG_FILE_VERSION (\d+)", handle.read(), re.M)
    if not found:
        raise replay.ReplayError("SYSTEM_CONFIG_FILE_VERSION not found in include/config.h")
    return int(found.group(1))


REST = 1200
VARIANTS = ("session", "late-start", "late-detected", "limit-change", "speed-change", "example")

# Settings of the pretend device, where they differ from the firmware's defaults.
SETTINGS = {
    "sensitivity_threshold": 500,
    "motor_max_speed": 200,
    "motor_ramp_time_s": 20,
    "cooldown_delay_ms": 3000,
    "cooldown_random_ms": 2000,
    "od_clench_arousal_boost": True,
    "record_auto_sessions": True,
    "record_knob_marks": True,
}


def squeeze(trace, start_s, height, rise_ms, hold_ms, fall_ms):
    """Add one squeeze: a smooth rise, a hold, a smooth fall."""
    start = int(start_s * 1000)
    for k in range(rise_ms + hold_ms + fall_ms):
        if k < rise_ms:
            level = 0.5 * (1 - math.cos(math.pi * k / rise_ms))
        elif k < rise_ms + hold_ms:
            level = 1.0
        else:
            level = 0.5 * (1 + math.cos(math.pi * (k - rise_ms - hold_ms) / fall_ms))
        if start + k < len(trace):
            trace[start + k] += height * level


def contractions(trace, first, marks):
    """The series of contractions, each a little later and a little weaker than the one before,
    on a raised level that comes and goes with the series. `first` is when the level rises."""
    marks.append(first - 4.0)
    squeeze(trace, first - 0.5, 150, 800, 9500, 3000)
    at, gap, height = first, 0.70, 320.0
    for k in range(11):
        squeeze(trace, at, height, 180, 80, 300)
        at += gap
        gap += 0.08
        height *= 0.94
    marks.append(first + 13.0)


def example_events(trace, marks):
    """Five approaches, each a build-up of squeezes that ends in a long hold, with quiet in
    between, and the series of contractions at the end."""
    for start in (30, 118, 214, 322, 410):
        for k, (offset, height, hold) in enumerate(((0, 170, 150), (9, 190, 150), (18, 230, 5500), (34, 250, 4200))):
            squeeze(trace, start + offset, height + 6 * k, 250, hold, 450)
        for k in range(5 + start // 200):
            squeeze(trace, start + 48 + k * 1.0, 215, 200, 100, 350)
    marks.append(60.0)
    marks.append(350.0)
    contractions(trace, 480.0, marks)


def pressure_trace(seed, variant="session"):
    """One value per millisecond, and the times (s) of the things in it."""
    rng = random.Random(seed)
    seconds = 560 if variant == "example" else 330
    trace = [0.0] * (seconds * 1000)
    marks = []
    if variant == "example":
        example_events(trace, marks)
        return finish(trace, rng), marks
    # Single squeezes, well apart.
    for start in (32, 41, 50, 258, 266):
        squeeze(trace, start, 180, 250, 150, 400)
    # Two long holds.
    squeeze(trace, 62, 260, 300, 6000, 500)
    squeeze(trace, 82, 240, 300, 4000, 500)
    # A train of quick squeezes, one a second.
    for k in range(7):
        squeeze(trace, 104 + k * 1.0, 220, 200, 100, 350)
    # Singles again, then a second, shorter train.
    for start in (135, 150):
        squeeze(trace, start, 200, 250, 150, 400)
    for k in range(4):
        squeeze(trace, 168 + k * 1.1, 210, 200, 100, 350)
    contractions(trace, 200.0, marks)
    return finish(trace, rng), marks


def finish(trace, rng):
    """Add the resting level, a slow drift and a little noise."""
    out = []
    for ms, value in enumerate(trace):
        drift = 40.0 * ms / len(trace) + 6.0 * math.sin(2 * math.pi * ms / 47000.0)
        out.append(int(round(REST + drift + value + rng.uniform(-3, 3))))
    return out


def without_settings(text):
    """The same recording as firmware before 2.1.3 wrote it: no settings=, set: or plugin: names."""
    text = re.sub(r"(?<=[,|])(?:settings=|set:|plugin:)[^|\r\n]*\|?", "", text)
    return re.sub(r"\|(?=\r?\n)", "", text)


def make(csv_path, config_path=None, variant="session", seed=1, quiet=True, overrides=None, do=()):
    """Write the recording and, unless None, its config.json. `overrides`: settings on top of SETTINGS.
    `do`: more things the pretend user does, [(ms, action)] (host.c, --do)."""
    if variant not in VARIANTS:
        raise replay.ReplayError("unknown variant %s (one of: %s)" % (variant, ", ".join(VARIANTS)))
    info = replay.Info(replay.build(quiet=quiet))
    trace, marks = pressure_trace(seed, variant)
    trace_path = csv_path + ".trace.tmp"
    with open(trace_path, "w") as handle:
        handle.write("\n".join(str(value) for value in trace))
        handle.write("\n")

    # What the pretend user does, and when (ms).
    actions = [(20000, "auto")]
    if variant == "late-start":
        actions.append((107200, "record"))
    elif variant == "late-detected":
        actions.append((205000, "record"))
    else:
        actions.append((20030, "record"))
    actions += [(int(t * 1000), "mark") for t in marks]
    if variant == "limit-change":
        actions.append((120000, "set:sensitivity_threshold:380"))
    if variant == "speed-change":
        actions.append((90000, "set:motor_max_speed:250"))
    if variant == "example":
        actions.append((250000, "set:sensitivity_threshold:420"))
        actions += [(520000, "manual"), (550000, "stop")]
    else:
        actions += [(240000, "manual"), (300000, "stop")]
    actions += do
    actions.sort(key=lambda action: action[0])

    settings = dict(SETTINGS)
    settings.update(overrides or {})
    command = [info.binary, "record", "--trace=" + trace_path, "--out=" + csv_path, "--seed=%d" % seed]
    command += ["--do=%d:%s" % action for action in actions]
    for key, value in settings.items():
        if info.settings[key][0] == "bool":
            value = "true" if value else "false"
        command.append("%s=%s" % (key, value))
    try:
        done = subprocess.run(command, capture_output=True, text=True)
    finally:
        os.remove(trace_path)
    if done.returncode != 0:
        raise replay.ReplayError("making the recording failed: " + done.stderr.strip())

    if config_path is None:
        return
    # The config.json of the pretend device: every setting, as the device saves it.
    config = {"$version": config_file_version()}
    for key, (kind, default, _, _) in info.settings.items():
        if kind == "string":
            config[key] = ""
        elif kind == "bool":
            config[key] = bool(settings.get(key, default))
        else:
            config[key] = settings.get(key, default)
    with open(config_path, "w") as handle:
        json.dump(config, handle, indent=2)
        handle.write("\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("csv", help="the recording to write")
    parser.add_argument("config", nargs="?", help="also write the pretend device's config.json here")
    parser.add_argument("--variant", default="session", choices=VARIANTS)
    parser.add_argument("--seed", type=int, default=1, help="another number gives other noise and cooldowns")
    args = parser.parse_args()
    try:
        make(args.csv, args.config, args.variant, args.seed, quiet=False)
    except replay.ReplayError as error:
        print("make_fixture: " + str(error), file=sys.stderr)
        return 2
    print("Wrote %s (synthetic: no person's data)" % " and ".join(filter(None, (args.csv, args.config))))
    return 0


if __name__ == "__main__":
    sys.exit(main())
