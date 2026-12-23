#!/usr/bin/env python3
"""Replay an Edge-o-Matic 3000 SD-card recording through the firmware's own control code.

    python3 tools/replay/replay.py check  LOG.csv
    python3 tools/replay/replay.py run    LOG.csv --limit 250 --gate 30 --boost on
    python3 tools/replay/replay.py sweep  LOG.csv --vary sensitivity_threshold=200:400:50
    python3 tools/replay/replay.py report LOG.csv -o report.html

A recording made before 2.1.3 does not hold its settings: give the config.json of that day after it.

The first run compiles the control code of this source tree with the C compiler (cc). Needs
Python 3.8 or later and nothing else. doc/Replay.md explains the output and what a replay cannot
tell you.
"""
import argparse
import hashlib
import itertools
import json
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))

# The firmware files the replay compiles as they are. The first four are included by the
# wrap_*.c files, which add access to their private state (or, for the waveform modes, give them
# the replay's own random draw).
WRAPPED = ["src/orgasm_control.c", "src/orgasm_detection.c", "src/config.c",
           "src/vibration_modes/waveform_controller.c"]
COMPILED = [
    "src/system/motor_output.c",
    "src/util/running_average.c",
    "src/vibration_modes/depletion_controller.c",
    "src/vibration_modes/enhancement_controller.c",
    "src/vibration_modes/pattern_controller.c",
    "src/vibration_modes/ramp_stop_controller.c",
    "src/util/arousal_limit.c",
    "src/util/control_report.c",
    "src/util/motor_pulse.c",
    "src/util/stop_latch.c",
    "src/util/inflation.c",
    "src/util/name_cut.c",
    "src/util/recording_csv.c",
    "src/util/recording_settings.c",
    "src/util/waveform_modes.c",
]
# The files whose Config.<name> are the settings the control code reads: all of the above but
# config.c, which names every setting.
CONTROL_SOURCES = ([name for name in WRAPPED if name != "src/config.c"] + COMPILED
                   + ["include/vibration_mode_controller.h"])
HOST = ["host.c", "wrap_control.c", "wrap_detection.c", "wrap_config.c", "wrap_waves.c",
        "replay_math.c"]
HOST_HEADERS = ["replay.h", "replay_math.h"]
INCLUDES = ["tools/replay/stubs", "test/test_native/stubs", "include"]
# For every build, the web page's too. -ffp-contract=off and replay_math.h (the replay's own expf,
# logf and powf) make the arithmetic the same on every computer and in a browser.
CFLAGS = ["-g0", "-std=gnu11", "-w", "-ffp-contract=off"]

EVENTS = ("edge", "orgasm", "denial", "permit")
DETECTOR_EVENTS = ("edge", "orgasm")
MODES = ("mode_manual", "mode_auto", "mode_plugin")
# The longest that arousal left over from before the first row is given to decay (see compare()).
SETTLE_MAX_MS = 30000
# A change that lands one or two rows early or late: the recording has whole milliseconds, the
# device works in microseconds.
SHIFT_ROWS = 2
AROUSAL_TOLERANCE = 3
BASELINE_TOLERANCE = 2
MOTOR_TOLERANCE = 1


class ReplayError(Exception):
    """A problem with the files or options given: shown without a traceback."""


# ---------------------------------------------------------------------------------------------
# Building the host program


def _files_for_digest():
    files = [os.path.join(HERE, name) for name in HOST + HOST_HEADERS]
    files += [os.path.join(ROOT, name) for name in WRAPPED + COMPILED]
    for include in INCLUDES:
        for folder, _, names in sorted(os.walk(os.path.join(ROOT, include))):
            files += [os.path.join(folder, name) for name in sorted(names) if name.endswith(".h")]
    return files


def _digest(files):
    sha = hashlib.sha256()
    for path in files:
        sha.update(os.path.relpath(path, ROOT).encode())
        with open(path, "rb") as handle:
            sha.update(handle.read())
    return sha.hexdigest()


_FIRMWARE_VERSION = []


def firmware_version():
    """The version the firmware built from this tree names itself, as its recordings write it in
    recording_start: EOM_VERSION (test builds) or bin/pio/build_flags.py's (git describe). None
    without git."""
    if not _FIRMWARE_VERSION:
        version = os.environ.get("EOM_VERSION", "").strip()
        if not version:
            try:
                out = subprocess.run([sys.executable, os.path.join(ROOT, "bin", "pio", "build_flags.py")],
                                     cwd=ROOT, capture_output=True, text=True, timeout=20)
                found = re.match(r"""^-DPROJECT_VER='"(.*)"'$""", out.stdout.strip())
                version = found.group(1) if out.returncode == 0 and found else ""
            except (OSError, subprocess.SubprocessError):
                version = ""
        # As src/util/recording_csv.c writes it: other characters become "_", cut to its room.
        version = re.sub(r"[^A-Za-z0-9.+_-]", "_", version)[:64 - 1 - len(START_PREFIX)]
        _FIRMWARE_VERSION.append(version or None)
    return _FIRMWARE_VERSION[0]


def source_commit():
    """The commit of the source tree (short), "+ local changes" if it has any; None without git."""
    try:
        head = subprocess.run(["git", "-C", ROOT, "rev-parse", "--short=8", "HEAD"],
                              capture_output=True, text=True, timeout=10)
        dirty = subprocess.run(["git", "-C", ROOT, "status", "--porcelain", "--untracked-files=no"],
                               capture_output=True, text=True, timeout=10)
    except (OSError, subprocess.SubprocessError):
        return None
    if head.returncode != 0 or not head.stdout.strip():
        return None
    return head.stdout.strip() + (" + local changes" if dirty.returncode == 0 and dirty.stdout.strip() else "")


def version_note(rec, own):
    """One line when the recording names another firmware than the replay's; None otherwise."""
    if rec.recorded_version is None or own is None or rec.recorded_version == own:
        return None
    return "Recorded with firmware %s; this replay runs %s. Results may differ." % (rec.recorded_version, own)


def control_id():
    """Names the control code this tool runs: a hash of the firmware files it compiles."""
    return _digest([os.path.join(ROOT, name) for name in WRAPPED + COMPILED])[:12]


def source_version():
    """`git describe` of the source tree, or None without git."""
    try:
        out = subprocess.run(
            ["git", "-C", ROOT, "describe", "--tags", "--always", "--dirty"],
            capture_output=True, text=True, timeout=10,
        )
    except (OSError, subprocess.SubprocessError):
        return None
    return out.stdout.strip() if out.returncode == 0 and out.stdout.strip() else None


def build(quiet=False):
    """Compile the host program if the sources changed since the last build; returns its path."""
    for name in WRAPPED + COMPILED:
        if not os.path.exists(os.path.join(ROOT, name)):
            raise ReplayError(
                "%s is missing: run this tool from a checkout of the firmware source" % name
            )
    build_dir = os.environ.get("REPLAY_BUILD_DIR") or os.path.join(HERE, "build")
    binary = os.path.join(build_dir, "replay-host")
    stamp = os.path.join(build_dir, "replay-host.sources")
    compiler = os.environ.get("CC", "cc")
    digest = _digest(_files_for_digest()) + " " + compiler
    try:
        with open(stamp) as handle:
            if handle.read() == digest and os.path.exists(binary):
                return binary
    except OSError:
        pass
    os.makedirs(build_dir, exist_ok=True)
    if not quiet:
        print("Compiling the control code (first run, or the sources changed)...", file=sys.stderr)
    command = [compiler, "-O1"] + CFLAGS + ["-include", os.path.join(HERE, "replay_math.h")]
    command += ["-I" + os.path.join(ROOT, include) for include in INCLUDES]
    command += [os.path.join(HERE, name) for name in HOST]
    command += [os.path.join(ROOT, name) for name in COMPILED]
    command += ["-lm", "-o", binary]
    try:
        done = subprocess.run(command, capture_output=True, text=True)
    except OSError as error:
        raise ReplayError(
            "cannot run the C compiler \"%s\" (%s). Install one (macOS: xcode-select --install; "
            "Debian/Ubuntu: sudo apt install build-essential) or set CC." % (compiler, error)
        )
    if done.returncode != 0:
        raise ReplayError("compiling the control code failed:\n" + done.stderr.strip())
    with open(stamp, "w") as handle:
        handle.write(digest)
    return binary


class Info:
    """What the compiled firmware files say: recording columns, event names, settings."""

    def __init__(self, binary):
        out = subprocess.run([binary, "info"], capture_output=True, text=True)
        if out.returncode != 0:
            raise ReplayError("the host program failed: " + out.stderr.strip())
        self.binary = binary
        self.header = ""
        self.markers = []
        self.enums = {}
        self.states = {}
        self.settings = {}  # key -> (type, default, storage min, storage max)
        for line in out.stdout.splitlines():
            kind, _, rest = line.partition(" ")
            parts = rest.split(" ")
            if kind == "header":
                self.header = rest
            elif kind == "marker":
                self.markers.append(parts[1])
            elif kind == "enum":
                self.enums.setdefault(parts[0], {})[parts[1]] = int(parts[2])
            elif kind == "state":
                self.states[int(parts[0])] = parts[1]
            elif kind == "setting":
                if parts[1] == "string":
                    self.settings[parts[0]] = ("string", None, None, None)
                else:
                    self.settings[parts[0]] = (parts[1], int(parts[2]), int(parts[3]), int(parts[4]))
        self.columns = self.header.split(",")
        self.control_keys = self._control_keys()

    def _control_keys(self):
        """The settings the control code reads: every Config.<name> in the files compiled."""
        names = set()
        for name in CONTROL_SOURCES:
            with open(os.path.join(ROOT, name), encoding="utf-8", errors="replace") as handle:
                names.update(re.findall(r"\bConfig\.(\w+)", handle.read()))
        return [key for key in self.settings if key in names]

    def default(self, key):
        return self.settings[key][1]


# ---------------------------------------------------------------------------------------------
# Reading a recording


class Recording:
    def __init__(self):
        self.path = ""
        self.kind = "full"  # full, or "no events column", "readings only"
        self.ms = []
        self.pressure = []
        self.avg = []
        self.arousal = []
        self.motor = []
        self.threshold = []
        self.state = []
        self.mode_used = []
        self.baseline = []
        self.sustained = []
        self.peaks = []
        self.interval = []
        self.events = []  # per row: tuple of names
        self.notes = []
        self.text = b""  # the rows as the host program reads them
        # Parts replayed one at a time, each from a fresh start (a restart or a long gap in the
        # file ends one). A file read strictly is one part.
        self.segments = []
        self.recorded_version = None  # recording_start=<version> of the first row, if it has one
        self.settings = None  # RecordedSettings: the settings the file names
        self.repairs = {}  # what a tolerant reading repaired or skipped: key -> [count, [lines]]
        self.read_lines = 0

    def __len__(self):
        return len(self.ms)

    def segment_of(self):
        """Per row: the index of its segment."""
        out = []
        for k, seg in enumerate(self.segments):
            out += [k] * (seg.end - seg.first)
        return out

    def event_rows(self, names):
        return [(i, name) for i, row in enumerate(self.events) for name in row if name in names]

    def marks(self):
        return [
            (i, name) for i, row in enumerate(self.events) for name in row
            if name.startswith("mark") or name == "calibration"
        ]

    def modes(self):
        """[(first row, mode name)] for each stretch of one mode."""
        out = []
        for i, row in enumerate(self.events):
            for name in row:
                if name in MODES and (not out or out[-1][1] != name[5:]):
                    out.append((i, name[5:]))
        return out

    def mode_at(self):
        """Per row: 'manual', 'auto' or 'plugin'."""
        out = []
        current = "manual"
        for row in self.events:
            for name in row:
                if name in MODES:
                    current = name[5:]
            out.append(current)
        return out


def _bad_format(path, first_line, info):
    columns = info.columns
    text = first_line.strip()
    hint = ""
    if not text:
        hint = "The file is empty."
    elif re.match(r"^[\d\s,.-]+$", text):
        hint = "The file has no header line: it is not a recording as the device wrote it."
    elif text.lstrip().startswith(("{", "[")):
        hint = "This is a JSON file, not a recording."
    elif "pressure" in text and "millis" not in text.split(",")[0]:
        hint = (
            "The columns are not those of an SD-card recording (a file saved by an app or a "
            "monitor has other columns)."
        )
    else:
        hint = "The first line is not the header of a recording."
    return ReplayError(
        "%s: not a recording this tool can read. %s\n  expected first line: %s\n  found:"
        "               %s" % (path, hint, ",".join(columns), text[:200] or "(nothing)")
    )


def load_recording(path, info, assume_mode=None, strict=True):
    """Read a recording. strict: refuse the whole file at the first damaged line (what `check`
    does); otherwise repair or skip damaged lines and split the file at restarts and long gaps
    (tolerant.py)."""
    if not strict:
        return load_tolerant(path, info, assume_mode, Recording, ReplayError, _bad_format)
    try:
        with open(path, "rb") as handle:
            raw = handle.read()
    except OSError as error:
        raise ReplayError("cannot read %s: %s" % (path, error.strerror or error))
    lines = raw.decode("utf-8-sig", errors="replace").splitlines()
    if not lines:
        raise _bad_format(path, "", info)
    header = lines[0].strip()
    columns = info.columns
    found = [name.strip() for name in header.split(",")]
    rec = Recording()
    rec.path = path
    rec.settings = RecordedSettings(info)
    if found == columns:
        rec.kind = "full"
    elif found == columns[:12]:
        rec.kind = "no events column"
    elif found == columns[:6]:
        rec.kind = "readings only"
    else:
        raise _bad_format(path, lines[0], info)
    if rec.kind != "full":
        if assume_mode is None:
            raise ReplayError(
                "%s: this recording is in an older format (%s; its columns end at \"%s\"). It "
                "does not say when automatic mode was on, so the replay cannot know who drove "
                "the motor. If you know, say so with --assume-mode auto or --assume-mode manual "
                "(for the whole file). The check is then limited to the columns the file has."
                % (path, rec.kind, found[-1])
            )
        rec.notes.append(
            "Older format (%s): the mode is taken as %s for the whole file, and only the "
            "columns the file has can be checked." % (rec.kind, assume_mode)
        )
    width = len(found)
    known = set(info.markers)
    unknown_events = {}
    versions = []
    wrapped = 0
    previous = None
    body = lines[1:]
    while body and not body[-1].strip():
        body.pop()
    for number, line in enumerate(body, start=2):
        if not line.strip():
            raise ReplayError("%s line %d: empty line inside the recording" % (path, number))
        fields = line.split(",")
        last = number == len(body) + 1
        try:
            if len(fields) != width:
                raise ValueError("%d columns, expected %d" % (len(fields), width))
            ms = int(fields[0])
            values = [int(fields[k]) for k in (1, 2, 3, 4, 5)]
            if width >= 12:
                state = int(fields[6])
                mode_used = fields[7].strip()
                if mode_used not in ("R", "S"):
                    raise ValueError("detect_mode_used is \"%s\", expected R or S" % mode_used)
                rest = [int(fields[k]) for k in (8, 9, 10, 11)]
            else:
                state, mode_used, rest = 0, "S", [-1, 0, 0, 0]
        except ValueError as error:
            if last and len(rec) > 0:
                rec.notes.append(
                    "The last line is cut short and was left out (the device was switched off "
                    "while it was writing?)."
                )
                break
            if fields and fields[0].strip() == lines[0].split(",")[0].strip():
                reason = ("a second header line (more than one recording in the file, or the device "
                          "restarted while recording)")
            elif str(error).startswith("invalid literal"):
                reason = "a value that is not a whole number (%s)" % str(error).split(": ", 1)[-1]
            else:
                reason = str(error)
            raise ReplayError("%s line %d: %s" % (path, number, reason))
        if ms >= 2 ** 31:
            # Some 2.1.1 test builds wrote the first row's time as a number just below 2^32 (a
            # time before the start).
            ms -= 2 ** 32
            wrapped += 1
        if previous is not None and ms < previous:
            raise ReplayError(
                "%s line %d: the time goes backwards (%d after %d). Two recordings joined into "
                "one file? Replay them one at a time." % (path, number, ms, previous)
            )
        previous = ms
        pressure, avg, arousal, motor, threshold = values
        if not 0 <= pressure <= 4095 or not 0 <= motor <= 255 or not 0 <= state <= 3:
            raise ReplayError(
                "%s line %d: a value is outside what the device writes (pressure 0-4095, motor "
                "0-255, detect_state 0-3)" % (path, number)
            )
        names = ()
        rec.settings.read(len(rec), fields[12] if width == 13 else "")
        if width == 13 and fields[12].strip():
            names, version = event_names(fields[12].strip(), known, unknown_events)
            if version is not None:
                versions.append(version)
        rec.ms.append(ms)
        rec.pressure.append(pressure)
        rec.avg.append(avg)
        rec.arousal.append(arousal)
        rec.motor.append(motor)
        rec.threshold.append(threshold)
        rec.state.append(state)
        rec.mode_used.append(mode_used)
        rec.baseline.append(rest[0])
        rec.sustained.append(rest[1])
        rec.peaks.append(rest[2])
        rec.interval.append(rest[3])
        rec.events.append(names)
    if len(rec) < 2:
        raise ReplayError("%s: the recording has fewer than two rows" % path)
    rec.recorded_version = versions[0] if versions else None
    if rec.kind != "full":
        rec.events[0] = ("mode_" + assume_mode,)
    elif not any(name in MODES for name in rec.events[0]):
        if assume_mode is None:
            raise ReplayError(
                "%s: the first row does not name the mode (mode_manual or mode_auto in the "
                "events column). Is the start of the file missing? If you know the mode at the "
                "start, give it with --assume-mode auto or --assume-mode manual." % path
            )
        rec.events[0] = rec.events[0] + ("mode_" + assume_mode,)
        rec.notes.append("The first row names no mode: taken as %s." % assume_mode)
    if wrapped:
        rec.notes.append(
            "%d row(s) at the start had a time just below 2^32 (an older test build): read as a time "
            "before 0." % wrapped
        )
    if unknown_events:
        rec.notes.append(
            "Events this firmware version does not know were left out: %s. The recording may "
            "come from a newer firmware." % ", ".join(sorted(unknown_events))
        )
    gaps = [b - a for a, b in zip(rec.ms, rec.ms[1:]) if b - a > 100]
    if gaps:
        rec.notes.append(
            "%d gap(s) of more than 100 ms between rows, the longest %d ms (the device was busy, "
            "for instance saving to the card). The control code counts such a step as 100 ms; "
            "the replay does the same." % (len(gaps), max(gaps))
        )
    rec.text = rows_text(rec, info, 0, len(rec), 0)
    rec.segments = [Segment(0, len(rec))]
    return rec


from tolerant import (  # noqa: E402,F401
    MAX_FILE_BYTES, SKIP_KEYS, START_PREFIX, RecordedSettings, Segment, event_names, load_tolerant,
    repair_summary, rows_text)


# ---------------------------------------------------------------------------------------------
# Reading settings


class Settings:
    def __init__(self, info):
        self.info = info
        self.values = {}  # key -> text, as given to the host program; missing = firmware default
        self.notes = []
        self.source = "the firmware's defaults"
        # Keys set for this run (--set, --vary): they stay as given, whatever the recording changed
        # them to while it ran.
        self.varied = set()

    def get(self, key):
        """The value in force, as an int (booleans 0 or 1)."""
        if key in self.values:
            text = self.values[key]
            return {"true": 1, "false": 0}[text] if text in ("true", "false") else int(text)
        return self.info.default(key)

    def copy(self):
        other = Settings(self.info)
        other.values = dict(self.values)
        other.notes = list(self.notes)
        other.source = self.source
        other.varied = set(self.varied)
        return other

    def over_time(self, key, rec):
        """[(first row, value)]: the value in force, with the recording's own changes."""
        out = [(0, self.get(key))]
        if key not in self.varied:
            probe = Settings(self.info)
            for row, name, text in rec.settings.changes:
                if name == key:
                    probe.values[key] = text
                    out.append((row, probe.get(key)))
        return out

    def set(self, key, value):
        """Set from text, as on a command line. Returns the text stored."""
        info = self.info
        match = [name for name in info.settings if name.lower() == key.lower()]
        if not match:
            near = [name for name in info.control_keys if key.lower() in name.lower()]
            raise ReplayError(
                "unknown setting \"%s\"%s. `replay.py settings` lists them." % (
                    key, " (did you mean %s?)" % ", ".join(near[:4]) if near else ""
                )
            )
        key = match[0]
        kind, _, low, high = info.settings[key]
        text = str(value).strip()
        if kind == "string":
            raise ReplayError("setting %s is text and plays no part in a replay" % key)
        if kind == "bool":
            lowered = text.lower()
            if lowered in ("true", "on", "yes", "1"):
                text = "true"
            elif lowered in ("false", "off", "no", "0"):
                text = "false"
            else:
                raise ReplayError("setting %s: \"%s\" is not on or off" % (key, value))
        else:
            names = info.enums.get(key, {})
            if text.lower() in names:
                text = str(names[text.lower()])
            try:
                number = int(text, 0)
            except ValueError:
                choices = " (or one of: %s)" % ", ".join(names) if names else ""
                raise ReplayError(
                    "setting %s: \"%s\" is not a whole number%s" % (key, value, choices)
                )
            if not low <= number <= high:
                raise ReplayError(
                    "setting %s: %d does not fit (%d to %d)" % (key, number, low, high)
                )
            text = str(number)
        self.values[key] = text
        self.varied.add(key)
        return key


def value_at(stretches, row):
    """The value at `row` of a list as Settings.over_time() gives it."""
    return [value for first, value in stretches if first <= row][-1]


def load_settings(path, info, rec=None):
    """The settings a recording was made with: its own (rec), and what it lacks from the config.json at
    `path` (None or "defaults": none given) or else the firmware's defaults."""
    settings = Settings(info)
    recorded = rec.settings if rec is not None else None
    if path not in (None, "defaults"):
        _read_config(path, info, settings, recorded.start if recorded else {})
        settings.varied.clear()
    if recorded is None:
        return settings
    if recorded.start:
        differ = [key for key, text in recorded.start.items() if settings.values.get(key, text) != text]
        if differ:
            settings.notes.append(
                "config.json differs from the recording in %d setting(s): %s. The recording's own are "
                "used." % (len(differ), ", ".join(differ))
            )
        settings.values.update(recorded.start)
        settings.source = "in the recording" + (
            "" if recorded.whole() or path in (None, "defaults") else ", the rest from " + path)
    if path in (None, "defaults") or recorded.whole():
        settings.notes += recorded_notes(recorded, info)
    return settings


def recorded_notes(recorded, info):
    """What a recording's own settings leave open, one line each."""
    notes = []
    if not recorded.start:
        notes.append(
            "The recording was made before 2.1.3: it does not hold its settings. This firmware's defaults "
            "are used; give the config.json of that day after the recording, or --set what differed."
        )
        return notes
    if not recorded.whole():
        notes.append(
            "The recording holds only %d%s of its settings (it is very short, or damaged). This firmware's "
            "defaults are used for the rest." % (
                recorded.listed, " of the %d" % recorded.expected if recorded.expected else "")
        )
    else:
        missing = [key for key in info.control_keys if key not in recorded.start]
        if missing:
            notes.append(
                "The recording has no value for %d setting(s) this firmware's control code reads; the "
                "defaults are used: %s." % (
                    len(missing), ", ".join("%s=%d" % (key, info.default(key)) for key in missing))
            )
    if recorded.unknown:
        notes.append(
            "The recording has %d setting(s) this firmware version does not know: %s. They were left out."
            % (len(recorded.unknown), ", ".join(sorted(recorded.unknown)))
        )
    return notes


def _read_config(path, info, settings, recorded):
    """The settings of a config.json, into `settings`. `recorded`: those the recording has itself."""
    try:
        with open(path, "rb") as handle:
            data = json.loads(handle.read().decode("utf-8-sig"))
    except OSError as error:
        raise ReplayError("cannot read %s: %s" % (path, error.strerror or error))
    except (ValueError, UnicodeDecodeError) as error:
        raise ReplayError(
            "%s is not a JSON file (%s). Give the config.json from the SD card." % (path, error)
        )
    if isinstance(data, dict) and "sensitivity_threshold" not in data:
        # A saved WebSocket reply: {"configList": {...}}.
        inner = [v for v in data.values() if isinstance(v, dict) and "sensitivity_threshold" in v]
        if len(inner) == 1:
            data = inner[0]
    if not isinstance(data, dict) or not any(key in info.settings for key in data):
        raise ReplayError(
            "%s does not look like the device's config.json (no setting of this firmware in "
            "it)." % path
        )
    settings.source = path
    unknown = []
    for key, value in data.items():
        if key.startswith(("$", "_")):
            continue
        if key not in info.settings:
            unknown.append(key)
            continue
        kind = info.settings[key][0]
        if kind == "string":
            continue
        if isinstance(value, bool):
            text = "true" if value else "false"
        elif isinstance(value, int) or (isinstance(value, float) and value == int(value)):
            text = str(int(value))
        else:
            raise ReplayError(
                "%s: setting %s is %s, expected %s" % (
                    path, key, json.dumps(value), "true or false" if kind == "bool" else "a whole number"
                )
            )
        try:
            settings.set(key, text)
        except ReplayError as error:
            raise ReplayError("%s: %s" % (path, error))
    missing = [key for key in info.control_keys if key not in data and key not in recorded]
    if missing:
        settings.notes.append(
            "config.json has no value for %d setting(s) the control code reads; the firmware's "
            "defaults are used, as the device does: %s. If the file is from an older firmware "
            "this is expected (new settings default to off)." % (
                len(missing), ", ".join("%s=%d" % (key, info.default(key)) for key in missing)
            )
        )
    if unknown:
        settings.notes.append(
            "config.json has %d setting(s) this firmware version does not know: %s. If they are "
            "control settings of a newer firmware, build this tool from that version." % (
                len(unknown), ", ".join(sorted(unknown))
            )
        )


# ---------------------------------------------------------------------------------------------
# Running the host program


class Result:
    def __init__(self):
        self.arousal = []
        self.avg = []
        self.motor = []
        self.threshold = []
        self.state = []
        self.mode_used = []
        self.baseline = []
        self.sustained = []
        self.peaks = []
        self.interval = []
        self.events = []
        self.ctl = []
        self.trough = []
        self.sync = None  # first row from which the detector's whole state is known
        self.jitter = []  # (row, low, high): the random part each followed cooldown must have had

    def event_rows(self, names):
        return [(i, name) for i, row in enumerate(self.events) for name in row if name in names]


def run_host(info, rec, settings, options=()):
    """Replay the recording. A recording read in segments (a restart or a long gap in the file) is
    replayed one segment at a time, each from a fresh start, and the results are put together."""
    segments = rec.segments
    if len(segments) <= 1:
        res = _run_text(info, rec.text, len(rec), settings, options)
        res.syncs = [res.sync]
        return res
    res = Result()
    res.syncs = []
    for seg in segments:
        shifted = []
        for option in options:
            match = re.match(r"^--at=(-?\d+):(.*)$", option)
            # --at is in the times shown (those of the whole file); the host reads the segment's own.
            shifted.append("--at=%d:%s" % (int(match.group(1)) - seg.offset, match.group(2)) if match else option)
        # What the recording had changed by then is still in force.
        now = settings.copy()
        now.values.update((key, text) for key, text in rec.settings.before(seg.first).items()
                          if key not in settings.varied)
        part = _run_text(info, seg.text, seg.end - seg.first, now, shifted)
        for name in ("arousal", "avg", "motor", "threshold", "state", "mode_used", "baseline",
                     "sustained", "peaks", "interval", "events", "ctl", "trough"):
            getattr(res, name).extend(getattr(part, name))
        sync = part.sync + seg.first if part.sync is not None else None
        res.syncs.append(sync)
        if res.sync is None and sync is not None and seg.first == 0:
            res.sync = sync
        res.jitter += [(row + seg.first, low, high) for row, low, high in part.jitter]
    return res


def _run_text(info, text, count, settings, options):
    command = [info.binary, "replay", "--card=-"] + list(options)
    command += ["--keep=" + key for key in sorted(settings.varied)]
    command += ["%s=%s" % item for item in settings.values.items()]
    done = subprocess.run(command, input=text, capture_output=True)
    if done.returncode != 0:
        raise ReplayError("the replay failed: " + done.stderr.decode(errors="replace").strip())
    res = Result()
    for line in done.stdout.decode().splitlines():
        if line.startswith("#"):
            parts = line.split()
            if parts[0] == "#sync" and res.sync is None:
                res.sync = int(parts[1])
            elif parts[0] == "#jitter":
                res.jitter.append((int(parts[1]), int(parts[3]), int(parts[4])))
            continue
        if line.startswith("millis"):
            continue
        f = line.split(",")
        res.avg.append(int(f[2]))
        res.arousal.append(int(f[3]))
        res.motor.append(int(f[4]))
        res.threshold.append(int(f[5]))
        res.state.append(int(f[6]))
        res.mode_used.append(f[7])
        res.baseline.append(int(f[8]))
        res.sustained.append(int(f[9]))
        res.peaks.append(int(f[10]))
        res.interval.append(int(f[11]))
        res.events.append(tuple(f[12].split("|")) if f[12] else ())
        res.ctl.append(int(f[13]))
        res.trough.append(int(f[14]))
    if len(res.arousal) != count:
        raise ReplayError("the replay returned %d rows for %d" % (len(res.arousal), count))
    return res


def host_options(args, rec):
    options = []
    if getattr(args, "at", None):
        for item in args.at:
            match = re.match(r"^([0-9.]+):(\w+)=(.+)$", item)
            if not match:
                raise ReplayError("--at %s: expected SECONDS:setting=value" % item)
            options.append("--at=%d:%s=%s" % (round(float(match.group(1)) * 1000), match.group(2), match.group(3)))
    if getattr(args, "follow_limit", False):
        options.append("--follow-limit=1")
    if getattr(args, "all_auto", False):
        options.append("--force-mode=auto")
    jitter = getattr(args, "jitter", None)
    if jitter not in (None, "card"):
        options.append("--jitter=%d" % int(jitter))
    for name in ("dev0_ms", "pre_steps", "seed_state", "seed_baseline", "seed_arousal",
                 "seed_sustained_ms", "seed_near_ago_ms"):
        value = getattr(args, name, None)
        if value is not None:
            options.append("--%s=%s" % (name.replace("_", "-"), value))
    return options


# ---------------------------------------------------------------------------------------------
# Comparing a replay with its recording


def clock(ms):
    sign = "-" if ms < 0 else ""
    ms = abs(ms)
    return "%s%d:%04.1f" % (sign, ms // 60000, (ms % 60000) / 1000.0)


def _runs(rows):
    """Consecutive row numbers as (first, last) pairs."""
    out = []
    for i in rows:
        if out and i == out[-1][1] + 1:
            out[-1][1] = i
        else:
            out.append([i, i])
    return out


def _match_events(recorded, replayed):
    """Pairs events of the same name at most SHIFT_ROWS apart. Returns (same, shifted, only
    recorded, only replayed)."""
    same, shifted = [], []
    left = list(recorded)
    extra = []
    for row, name in replayed:
        if (row, name) in left:
            left.remove((row, name))
            same.append((row, name))
            continue
        near = [item for item in left if item[1] == name and abs(item[0] - row) <= SHIFT_ROWS]
        if near:
            left.remove(near[0])
            shifted.append((near[0][0], row, name))
        else:
            extra.append((row, name))
    return same, shifted, left, extra


class Check:
    def __init__(self):
        self.ok = True
        self.lines = []
        self.problems = []
        self.hints = []
        self.state_mismatch_rows = 0
        self.events_recorded = 0

    def add(self, good, text):
        self.lines.append(("ok  " if good else "FAIL") + "  " + text)
        if not good:
            self.ok = False


def compare(rec, res, settings):
    """Row by row: does the replay give what the device recorded?"""
    check = Check()
    count = len(rec)
    modes = rec.mode_at()
    has_detect = rec.kind != "readings only"
    has_events = rec.kind == "full"

    # A recording does not begin at power-on. What the device did before the first row is not in
    # the file, so the first rows can differ: until the recording shows the detector at rest,
    # and until arousal left over from before the first row has decayed. Those rows are not
    # checked; SETTLE_MAX_MS is the longest that arousal is given. A file read in segments
    # (restarts, long gaps) has such a beginning at every segment.
    segments = rec.segments
    syncs = getattr(res, "syncs", None) or [res.sync]
    checked = [False] * count  # rows the check compares
    detected = [False] * count  # rows where the detector's state is known as well
    for k, seg in enumerate(segments):
        sync = syncs[k]
        first, end = seg.first, seg.end
        settle = first
        for i in range(first, end):
            if rec.ms[i] - rec.ms[first] >= SETTLE_MAX_MS:
                break
            if abs(rec.arousal[i] - res.arousal[i]) > AROUSAL_TOLERANCE:
                settle = i + 1
        start = max(settle, sync if sync is not None else first)
        if k == 0:
            check.start = start
        for i in range(start, end):
            checked[i] = True
            detected[i] = sync is not None
        if start > first:
            why = []
            if sync is not None and sync > first:
                why.append("the detector is away from rest until %s" % clock(rec.ms[sync] - rec.ms[first]))
            if settle > first:
                why.append("arousal is out of step by up to %d until %s" % (
                    max(abs(rec.arousal[i] - res.arousal[i]) for i in range(first, settle)),
                    clock(rec.ms[settle] - rec.ms[first]) if settle < end else "the end"))
            if k == 0:
                check.lines.append(
                    "--    the first %s are not checked: the recording begins in the middle of things "
                    "(%s), and what the device did before the first row is not in the file" % (
                        clock(rec.ms[min(start, count - 1)] - rec.ms[0]), "; ".join(why)))
            else:
                check.lines.append(
                    "--    after the break at %s (%s): the first %s are not checked, the replay "
                    "starts afresh there (%s)" % (
                        clock(rec.ms[first]), seg.label(), clock(rec.ms[min(start, end - 1)] - rec.ms[first]),
                        "; ".join(why)))
        elif k > 0:
            check.lines.append("--    after the break at %s (%s): the replay starts afresh there" % (
                clock(rec.ms[first]), seg.label()))
    sync = next((item for item in syncs if item is not None), None)
    rows = [i for i in range(count) if checked[i]]
    detector_rows = [i for i in range(count) if detected[i]]

    # The limit in force.
    bad = [i for i in range(count) if rec.threshold[i] != res.threshold[i]]
    check.threshold_rows = bad
    if bad:
        i = bad[0]
        check.add(False, "limit: %d rows differ, first at %s (recording %d, replay %d)" % (
            len(bad), clock(rec.ms[i]), rec.threshold[i], res.threshold[i]))
    else:
        check.add(True, "limit: the same in all %d rows" % count)

    # The detector.
    if not has_detect:
        check.lines.append("--    detector: not in this recording's columns")
    elif sync is None:
        check.add(False, "detector: the recording never shows the detector at rest, so its state "
                         "cannot be followed")
    else:
        bad = [i for i in detector_rows if rec.state[i] != res.state[i]]
        runs = _runs(bad)
        long_runs = [run for run in runs if run[1] - run[0] + 1 > SHIFT_ROWS]
        check.state_mismatch_rows = len(bad)
        text = "detector state: %d of %d rows differ" % (len(bad), len(detector_rows))
        if bad and not long_runs:
            text += " (%d change(s) one or two rows early or late: rounding)" % len(runs)
        elif long_runs:
            first = long_runs[0][0]
            text += ", first at %s for %d rows (recording %d, replay %d)" % (
                clock(rec.ms[first]), long_runs[0][1] - first + 1, rec.state[first], res.state[first])
        check.add(not long_runs, text)
        worst = max([abs(rec.baseline[i] - res.baseline[i]) for i in detector_rows] or [0])
        check.add(worst <= BASELINE_TOLERANCE, "detector baseline: largest difference %d" % worst)

    # Events.
    if has_events:
        recorded = [(i, n) for i, n in rec.event_rows(EVENTS)
                    if (detected if n in DETECTOR_EVENTS else checked)[i]]
        replayed = [(i, n) for i, n in res.event_rows(EVENTS)
                    if (detected if n in DETECTOR_EVENTS else checked)[i]]
        same, shifted, missing, extra = _match_events(recorded, replayed)
        check.events_recorded = len(recorded)
        text = "events: %d recorded, %d replayed at the same row" % (len(recorded), len(same))
        if shifted:
            text += ", %d one or two rows off" % len(shifted)
        if missing:
            text += "; not replayed: " + ", ".join(
                "%s %s" % (n, clock(rec.ms[i])) for i, n in missing[:5])
        if extra:
            text += "; only in the replay: " + ", ".join(
                "%s %s" % (n, clock(rec.ms[i])) for i, n in extra[:5])
        check.add(not missing and not extra, text)
    else:
        check.lines.append("--    events: not in this recording's columns")

    # Arousal and the motor.
    diffs = [abs(rec.arousal[i] - res.arousal[i]) for i in rows]
    worst = max(diffs or [0])
    check.add(worst <= AROUSAL_TOLERANCE, "arousal: largest difference %d (%d of %d rows differ; "
              "1 or 2 is rounding)" % (worst, sum(1 for d in diffs if d), len(diffs)))
    auto = [i for i in rows if modes[i] == "auto"]
    if auto:
        worst = max(abs(rec.motor[i] - res.motor[i]) for i in auto)
        differing = sum(1 for i in auto if rec.motor[i] != res.motor[i])
        check.add(worst <= MOTOR_TOLERANCE, "motor in automatic mode: largest difference %d (%d of "
                  "%d rows differ)" % (worst, differing, len(auto)))
        top = settings.over_time("motor_max_speed", rec)
        over = [i for i in auto if rec.motor[i] > (top[0][1] if len(top) == 1 else value_at(top, i))]
        if over and worst > MOTOR_TOLERANCE:
            check.hints.append(
                "The motor reached %d in the recording, above motor_max_speed %d in the settings: "
                "the setting was changed during or after the recording. If it was changed during "
                "it, add --at %.1f:motor_max_speed=%d (the time of the change, at the latest); "
                "if after, --set motor_max_speed=<the old value>." % (
                    max(rec.motor[i] for i in over), value_at(top, over[0]),
                    rec.ms[over[0]] / 1000.0, max(rec.motor[i] for i in over)))

    # The random part of each cooldown, worked out from where the motor restarted.
    if res.jitter:
        spreads = settings.over_time("cooldown_random_ms", rec)
        delays = settings.over_time("cooldown_delay_ms", rec)

        def most(row):
            # The random part was drawn at the stop: the setting as it was then, or later.
            stop = row
            while stop > 0 and "denial" not in rec.events[stop]:
                stop -= 1
            return max(value_at(spreads, stop), value_at(spreads, row))

        if len(spreads) == 1:
            bad = [item for item in res.jitter if item[2] < 0 or item[1] >= max(spreads[0][1], 1)]
        else:
            bad = [item for item in res.jitter if item[2] < 0 or item[1] >= max(most(item[0]), 1)]
        text = "cooldowns: %d restart(s) taken from the recording" % len(res.jitter)
        if bad:
            row, low, high = bad[0]
            text += "; %d of them not possible with cooldown_delay_ms %d and cooldown_random_ms %d " \
                    "(the one ending at %s lasted %d ms)" % (
                        len(bad), value_at(delays, row), value_at(spreads, row), clock(rec.ms[row]),
                        high + value_at(delays, row))
        else:
            text += ", all within the cooldown settings"
        check.add(not bad, text)
    return check


def limit_stretches(rec):
    """[(first row, limit)] for each stretch of one recorded limit."""
    out = []
    for i, value in enumerate(rec.threshold):
        if not out or out[-1][1] != value:
            out.append((i, value))
    return out


# ---------------------------------------------------------------------------------------------
# Commands


def describe(rec, settings, info, short=False):
    lines = []
    seconds = (rec.ms[-1] - rec.ms[0]) / 1000.0
    shown = os.path.basename if short else (lambda path: path)
    lines.append("Recording: %s" % shown(rec.path))
    lines.append("  %d rows, %s, %.1f rows a second%s" % (
        len(rec), clock(rec.ms[-1] - rec.ms[0]), (len(rec) - 1) / seconds if seconds > 0 else 0,
        "" if rec.kind == "full" else " (older format: %s)" % rec.kind))
    modes = rec.modes()
    parts = []
    for k, (row, name) in enumerate(modes[:8]):
        end = rec.ms[modes[k + 1][0]] if k + 1 < len(modes) else rec.ms[-1]
        parts.append("%s %s-%s" % (name, clock(rec.ms[row]), clock(end)))
    lines.append("  modes: " + ", ".join(parts) + (" ..." if len(modes) > 8 else ""))
    counts = {}
    for _, name in rec.event_rows(EVENTS) + rec.marks():
        counts[name] = counts.get(name, 0) + 1
    lines.append("  recorded events: " + (", ".join("%d %s" % (n, name) for name, n in sorted(counts.items())) or "none"))
    lines.append("Settings: %s" % shown(settings.source))
    changes = rec.settings.changes
    if changes:
        lines.append("  changed during the recording: " + ", ".join(
            "%s=%s from %s" % (key, {"true": "1", "false": "0"}.get(text, text), clock(rec.ms[row]))
            for row, key, text in changes[:8]) + (" ..." if len(changes) > 8 else ""))
    if rec.settings.plugins:
        lines.append("Plugins loaded: %s (a replay does not run them)" % ", ".join(rec.settings.plugins))
    version = source_version()
    lines.append("Control code: this source tree%s, id %s" % (
        " (%s)" % version if version else "", control_id()))
    for note in rec.notes + settings.notes:
        lines.append("Note: " + note)
    note = version_note(rec, firmware_version())
    if note:
        lines.append("Note: " + note)
    lines += repair_summary(rec, clock)
    return lines


def apply_overrides(args, settings):
    """--set and its short forms. Returns [(key, old, new)] of what changed."""
    changed = []
    pairs = []
    for item in getattr(args, "set", None) or []:
        key, eq, value = item.partition("=")
        if not eq:
            raise ReplayError("--set %s: expected setting=value" % item)
        pairs.append((key, value))
    for option, key in (("limit", "sensitivity_threshold"), ("gate", "arousal_peak_min_amplitude"),
                        ("boost", "od_clench_arousal_boost"), ("od_mode", "od_mode"),
                        ("vibration_mode", "vibration_mode")):
        value = getattr(args, option, None)
        if value is not None:
            pairs.append((key, value))
    for key, value in pairs:
        probe = settings.copy()
        name = probe.set(key, value)
        old = settings.get(name)
        settings.set(name, value)
        if settings.get(name) != old:
            changed.append((name, old, settings.get(name)))
    return changed


def cmd_check(args, info):
    try:
        rec = load_recording(args.recording, info, args.assume_mode)
    except ReplayError as error:
        if getattr(error, "needs_mode", False) or "older format" in str(error) or "name the mode" in str(error):
            raise
        raise ReplayError(str(error) + "\n(`check` reads a file strictly. `run`, `sweep` and `report` "
                          "read a damaged file with repairs and say what they repaired.)")
    settings = load_settings(args.config, info, rec)
    changed = apply_overrides(args, settings)
    options = host_options(args, rec)
    print("\n".join(describe(rec, settings, info)))
    for key, old, new in changed:
        print("Setting changed for this run: %s %s -> %s" % (key, old, new))
    res = run_host(info, rec, settings, options)
    check = compare(rec, res, settings)
    print("\nCheck: does the replay give what the device recorded?")
    print("\n".join("  " + line for line in check.lines))
    followed = None
    if check.threshold_rows and not args.follow_limit:
        # The limit is not what the settings say: try again with the limit the recording shows.
        res2 = run_host(info, rec, settings, options + ["--follow-limit=1"])
        followed = compare(rec, res2, settings)
        stretches = limit_stretches(rec)
        print("\nThe limit in the recording is not the one the settings give (%d)." % res.threshold[0])
        if len(stretches) == 1:
            print("It is %d throughout: the settings are not those of the recording." % stretches[0][1])
            if not settings.get("cal_enabled"):
                print("Use --set sensitivity_threshold=%d." % stretches[0][1])
        else:
            print("It changes during the recording (the knob, an app or a plugin): " + ", ".join(
                "%d from %s" % (value, clock(rec.ms[row])) for row, value in stretches[:8]) +
                (" ..." if len(stretches) > 8 else ""))
            print("Use --follow-limit to replay with the recorded limit at every row.")
        print("\nCheck again, with the limit taken from the recording (--follow-limit):")
        print("\n".join("  " + line for line in followed.lines))
    for hint in check.hints:
        print("\nHint: " + hint)
    print()
    if check.ok:
        print("PASS: the replay reproduces this recording. What-if runs start from a replay that "
              "is known to be right.")
        return 0
    if followed is not None and followed.ok:
        print("PASS with the recorded limit: the replay reproduces this recording once the limit "
              "is taken from it (see above). Use the option named above in `run` and `sweep`.")
        return 0
    print("FAIL: the replay does not reproduce this recording, so what-if results for it are not "
          "to be trusted. Usual causes:")
    if not rec.settings.whole():
        print("  - the settings are not those the recording was made with (one was changed since, or "
              "during the recording: see --set and --at);")
    print("  - the recording was made by a firmware version whose control code differs from this "
          "source tree: check out that version and run its tool;")
    print("  - rows are missing from the file.")
    return 1


def nearest(row, items, rec):
    """The item of [(row, name)] nearest in time to `row`: (name, seconds from row to it) or None."""
    if not items:
        return None
    best = min(items, key=lambda item: abs(rec.ms[item[0]] - rec.ms[row]))
    return best[1], (rec.ms[best[0]] - rec.ms[row]) / 1000.0, best[0]


def relative(found, rec):
    if found is None:
        return "-"
    name, seconds, row = found
    if abs(seconds) < 0.05:
        return "at %s (%s)" % (name, clock(rec.ms[row]))
    return "%.1f s %s %s (%s)" % (abs(seconds), "before" if seconds > 0 else "after", name, clock(rec.ms[row]))


class Outcome:
    """What one replay did, set against its recording."""

    def __init__(self, rec, res):
        self.rec = rec
        self.res = res
        # Detector events count only where the detector's state is known: from each segment's
        # "#sync" row on.
        syncs = getattr(res, "syncs", None) or [res.sync]
        known = [False] * len(rec)
        for seg, sync in zip(rec.segments, syncs):
            if sync is not None:
                for i in range(sync, seg.end):
                    known[i] = True
        self.stops = [i for i, _ in res.event_rows(("denial",))]
        self.permits = [i for i, _ in res.event_rows(("permit",))]
        self.reports = [i for i, _ in res.event_rows(("orgasm",)) if known[i]]
        self.edges = [i for i, _ in res.event_rows(("edge",)) if known[i]]
        self.recorded_stops = rec.event_rows(("denial",))
        self.recorded_reports = [(i, n) for i, n in rec.event_rows(("orgasm",)) if known[i]]
        self.marks = rec.marks()
        # The step into a segment is a break, not time the device ran.
        firsts = set(seg.first for seg in rec.segments)
        auto = [i for i in range(1, len(rec)) if res.ctl[i] >= 0 and i not in firsts]
        self.auto_ms = sum(rec.ms[i] - rec.ms[i - 1] for i in auto)
        self.motor_ms = sum(rec.ms[i] - rec.ms[i - 1] for i in auto if res.motor[i] > 0)

    def stop_table(self):
        rec, res = self.rec, self.res
        rows = []
        for k, i in enumerate(self.stops, start=1):
            before = res.motor[i - 1] if i > 0 else 0
            rows.append([
                str(k), clock(rec.ms[i]), "%d / %d" % (res.arousal[i], res.threshold[i]), str(before),
                relative(nearest(i, self.marks, rec), rec),
                relative(nearest(i, self.recorded_stops, rec), rec),
                relative(nearest(i, self.recorded_reports, rec), rec),
            ])
        return rows


def stop_range(info, rec, settings, options, args):
    """The number of stops with the shortest and the longest random part of a cooldown, for the
    cooldowns the recording does not have (the replay itself gives them half). None when it
    plays no part."""
    spread = settings.get("cooldown_random_ms")
    if spread <= 1 or getattr(args, "jitter", "card") != "card":
        return None
    counts = []
    for value in (0, spread - 1):
        res = run_host(info, rec, settings, list(options) + ["--jitter-other=%d" % value])
        counts.append(len(res.event_rows(("denial",))))
    return min(counts), max(counts)


def table(headers, rows):
    widths = [max(len(str(x)) for x in column) for column in zip(headers, *rows)] if rows else [len(h) for h in headers]
    out = ["  ".join(h.ljust(w) for h, w in zip(headers, widths)).rstrip()]
    out.append("  ".join("-" * w for w in widths))
    for row in rows:
        out.append("  ".join(str(x).ljust(w) for x, w in zip(row, widths)).rstrip())
    return out


def near_breaks(rec):
    """What a replay of a file with breaks (restarts, long gaps) cannot know."""
    if len(rec.segments) <= 1 and not rec.repairs:
        return []
    out = []
    if len(rec.segments) > 1:
        out.append(
            "Less reliable near a break: the replay starts afresh after each restart or gap (%s), "
            "without what the device did before it, so the rows after one may differ from what the "
            "device did: arousal for some seconds, the motor's ramp and the detector's baseline for "
            "a minute or more." % (
                ", ".join("%s at %s" % (seg.label(), clock(rec.ms[seg.first])) for seg in rec.segments[1:])))
    skipped = sum(count for key, (count, _) in rec.repairs.items() if key in SKIP_KEYS)
    if skipped:
        out.append(
            "Rows next to skipped lines are less reliable too: the control code sees a longer step "
            "there, as after a stall.")
    return out


OPEN_LOOP = (
    "Open loop: the pressure is the recorded one. From the first stop that differs from the "
    "recording on, the body would have answered differently, so later rows show what the device "
    "would have done with this pressure, not what would have happened."
)


def cmd_run(args, info):
    rec = load_recording(args.recording, info, args.assume_mode, strict=args.strict)
    settings = load_settings(args.config, info, rec)
    changed = apply_overrides(args, settings)
    print("\n".join(describe(rec, settings, info)))
    if changed:
        print("What if: " + ", ".join("%s %s -> %s" % item for item in changed))
    else:
        print("What if: no setting changed (this is the replay `check` compares)")
    if args.all_auto:
        print("What if: automatic mode for the whole recording")
    options = host_options(args, rec)
    res = run_host(info, rec, settings, options)
    outcome = Outcome(rec, res)
    print()
    print("Stops (denials): %d in the replay, %d in the recording" % (
        len(outcome.stops), len(outcome.recorded_stops)))
    spread = stop_range(info, rec, settings, options, args)
    if spread and spread != (len(outcome.stops), len(outcome.stops)):
        print("  (%d to %d, depending on the random part of the cooldowns the recording does not "
              "have; the table gives each of them half of cooldown_random_ms)" % spread)
    if outcome.stops:
        print("\n".join("  " + line for line in table(
            ["#", "time", "arousal / limit", "motor", "nearest mark", "nearest recorded stop",
             "nearest recorded orgasm"], outcome.stop_table())))
    if outcome.permits:
        print("Permits (the vibration mode carried on at the limit): %d" % len(outcome.permits))
    print("Orgasm reports (orgasm_start): %d in the replay%s, %d in the recording%s" % (
        len(outcome.reports),
        " at " + ", ".join("%s (%s)" % (clock(rec.ms[i]), "series" if "series" in res.events[i]
                                         else "rhythm" if res.mode_used[i] == "R" else "hold")
                           for i in outcome.reports) if outcome.reports else "",
        len(outcome.recorded_reports),
        " at " + ", ".join(clock(rec.ms[i]) for i, _ in outcome.recorded_reports)
        if outcome.recorded_reports else ""))
    print("Clench starts (edge_start): %d" % len(outcome.edges))
    if outcome.auto_ms:
        print("Motor on for %d%% of the %s in automatic mode" % (
            round(100.0 * outcome.motor_ms / outcome.auto_ms), clock(outcome.auto_ms)))
    else:
        print("No automatic mode in this recording: nothing stops the motor. Use --all-auto to "
              "ask what automatic mode would have done with this pressure.")
    if len(rec.segments) > 1:
        print("Note: orgasm reports and clench starts are listed only where the detector's state is "
              "known: " + "; ".join(
                  "%s-%s %s" % (clock(rec.ms[seg.first]), clock(rec.ms[seg.end - 1]),
                                "not followed" if sync is None else "from %s" % clock(rec.ms[sync]))
                  for seg, sync in zip(rec.segments, res.syncs)) + ".")
    elif res.sync is None:
        print("Note: the detector's state could not be followed (the recording never shows it at "
              "rest): orgasm reports and clench starts are not listed.")
    elif res.sync > 0:
        print("Note: orgasm reports and clench starts are listed from %s on, where the detector's "
              "state is known." % clock(rec.ms[res.sync]))
    for line in near_breaks(rec):
        print(line)
    print()
    print(OPEN_LOOP)
    if args.rows:
        write_rows(args.rows, rec, res, info)
        print("Rows written to %s" % args.rows)
    return 0


def write_rows(path, rec, res, info):
    names = {0: "running", 1: "cooldown", 2: "resuming", -1: ""}
    with open(path, "w") as handle:
        handle.write(info.header + ",control,recorded_arousal,recorded_motor,recorded_events\n")
        for i in range(len(rec)):
            handle.write("%d,%d,%d,%d,%d,%d,%d,%s,%d,%d,%d,%d,%s,%s,%d,%d,%s\n" % (
                rec.ms[i], rec.pressure[i], res.avg[i], res.arousal[i], res.motor[i],
                res.threshold[i], res.state[i], res.mode_used[i], res.baseline[i], res.sustained[i],
                res.peaks[i], res.interval[i], "|".join(res.events[i]), names[res.ctl[i]],
                rec.arousal[i], rec.motor[i], "|".join(rec.events[i])))


def parse_vary(item, settings):
    key, eq, spec = item.partition("=")
    if not eq:
        raise ReplayError("--vary %s: expected setting=a,b,c or setting=first:last:step" % item)
    values = []
    for part in spec.split(","):
        if ":" in part:
            pieces = part.split(":")
            try:
                first, last = int(pieces[0]), int(pieces[1])
                step = int(pieces[2]) if len(pieces) > 2 else 1
            except ValueError:
                raise ReplayError("--vary %s: first:last:step must be whole numbers" % item)
            if step <= 0 or last < first:
                raise ReplayError("--vary %s: needs first <= last and a step above 0" % item)
            values += [str(v) for v in range(first, last + 1, step)]
        else:
            values.append(part)
    probe = settings.copy()
    name = None
    for value in values:
        name = probe.set(key, value)  # checks every value now, before any run
    return name, values


def cmd_sweep(args, info):
    rec = load_recording(args.recording, info, args.assume_mode, strict=args.strict)
    settings = load_settings(args.config, info, rec)
    changed = apply_overrides(args, settings)
    varied = [parse_vary(item, settings) for item in args.vary]
    combos = list(itertools.product(*[values for _, values in varied]))
    if len(combos) > 500:
        raise ReplayError("%d runs asked for; 500 at most" % len(combos))
    print("\n".join(describe(rec, settings, info)))
    if changed:
        print("Fixed for all runs: " + ", ".join("%s %s -> %s" % item for item in changed))
    options = host_options(args, rec)
    keys = [key for key, _ in varied]
    summary, details, long_rows = [], [], []
    for combo in combos:
        trial = settings.copy()
        for key, value in zip(keys, combo):
            trial.set(key, value)
        res = run_host(info, rec, trial, options)
        outcome = Outcome(rec, res)
        shown = [str(trial.get(key)) for key in keys]
        same = sum(1 for i in outcome.stops
                   if any(abs(i - j) <= SHIFT_ROWS for j, _ in outcome.recorded_stops))
        spread = stop_range(info, rec, trial, options, args)
        stops = str(len(outcome.stops))
        if spread and spread != (len(outcome.stops), len(outcome.stops)):
            stops += " (%d-%d)" % spread
        summary.append(shown + [
            stops, str(same), clock(rec.ms[outcome.stops[0]]) if outcome.stops else "-",
            str(len(outcome.reports)),
            ", ".join(clock(rec.ms[i]) for i in outcome.reports) or "-",
            str(len(outcome.edges)),
            "%d%%" % round(100.0 * outcome.motor_ms / outcome.auto_ms) if outcome.auto_ms else "-",
        ])
        stop_rows = outcome.stop_table()
        details.append((shown, stop_rows))
        for row in stop_rows:
            long_rows.append(shown + ["stop"] + row[1:])
        for i in outcome.reports:
            long_rows.append(shown + ["orgasm_start", clock(rec.ms[i]), "", "",
                                      relative(nearest(i, outcome.marks, rec), rec),
                                      relative(nearest(i, outcome.recorded_stops, rec), rec),
                                      relative(nearest(i, outcome.recorded_reports, rec), rec)])
    print()
    print("In the recording: stops %d, orgasm reports %d, marks %d" % (
        len(rec.event_rows(("denial",))), len(rec.event_rows(("orgasm",))), len(rec.marks())))
    print()
    print("\n".join(table(
        keys + ["stops", "as recorded", "first stop", "orgasm reports", "at", "clench starts", "motor on"],
        summary)))
    if not args.no_details:
        for shown, stop_rows in details:
            print()
            print(", ".join("%s=%s" % pair for pair in zip(keys, shown)) + ": " +
                  ("%d stop(s)" % len(stop_rows) if stop_rows else "no stops"))
            if stop_rows:
                print("\n".join("  " + line for line in table(
                    ["#", "time", "arousal / limit", "motor", "nearest mark", "nearest recorded stop",
                     "nearest recorded orgasm"], stop_rows)))
    if args.csv:
        with open(args.csv, "w") as handle:
            handle.write(",".join(keys + ["event", "time", "arousal_limit", "motor_before",
                                           "nearest_mark", "nearest_recorded_stop",
                                           "nearest_recorded_orgasm"]) + "\n")
            for row in long_rows:
                handle.write(",".join('"%s"' % cell if "," in cell else cell for cell in row) + "\n")
        print("\nTable written to %s" % args.csv)
    if any("(" in row[len(keys)] for row in summary):
        print("\nStops \"n (a-b)\": n with half of cooldown_random_ms for every cooldown the "
              "recording does not have, a to b with the shortest and the longest.")
    for line in near_breaks(rec):
        print(line)
    print()
    print(OPEN_LOOP)
    print("One recording of one person on one day says what these settings do with that "
          "pressure. It is not advice on what the settings should be.")
    return 0


def cmd_report(args, info):
    import report_html

    rec = load_recording(args.recording, info, args.assume_mode, strict=args.strict)
    settings = load_settings(args.config, info, rec)
    base = settings.copy()
    changed = apply_overrides(args, settings)
    options = host_options(args, rec)
    res = run_host(info, rec, settings, options)
    check = None
    if not changed and not args.all_auto:
        check = compare(rec, res, settings)
    html = report_html.render(rec, res, Outcome(rec, res), check, changed, describe(rec, base, info, short=True),
                              clock, OPEN_LOOP, bool(args.all_auto), near_breaks(rec))
    with open(args.output, "w", encoding="utf-8") as handle:
        handle.write(html)
    print("Report written to %s (it contains the recording: keep it as private as the recording)"
          % args.output)
    return 0


def cmd_settings(args, info):
    print("Settings the control code reads (name, firmware default). Set one with --set name=value.")
    rows = []
    for key in info.control_keys:
        kind, default = info.settings[key][0], info.settings[key][1]
        if kind == "bool":
            shown = "on" if default else "off"
        else:
            shown = str(default)
            names = [name for name, value in info.enums.get(key, {}).items() if value == default]
            if names:
                shown += " (%s; one of %s)" % (names[0], ", ".join(info.enums[key]))
        rows.append([key, shown])
    print("\n".join(table(["setting", "default"], rows)))
    print("\ndoc/Configuration.md says what each one does.")
    return 0


def cmd_version(args, info):
    version = source_version()
    print("Replay tool for the control code of this source tree")
    print("  source: %s" % (version or "unknown (no git)"))
    print("  firmware version (as its recordings name it): %s" % (firmware_version() or "unknown (no git)"))
    print("  control code id: %s (a hash of the firmware files compiled; it changes when they do)"
          % control_id())
    print("  recording columns: %s" % info.header)
    print("  settings known: %d, %d of them read by the control code" % (
        len(info.settings), len(info.control_keys)))
    return 0


def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="replay.py",
        description="Replay an Edge-o-Matic 3000 SD-card recording through the firmware's own "
                    "control code. See doc/Replay.md.",
    )
    sub = parser.add_subparsers(dest="command")

    def common(p, what_if=True):
        p.add_argument("recording", help="the CSV the device wrote to the SD card (log-....csv)")
        p.add_argument("config", nargs="?",
                       help="the config.json from the SD card, for a recording made before 2.1.3: it fills "
                            "what the recording does not say of its settings")
        p.add_argument("--set", action="append", metavar="SETTING=VALUE",
                       help="replay with this setting instead of the recording's (repeatable)")
        p.add_argument("--at", action="append", metavar="SECONDS:SETTING=VALUE",
                       help="a setting that was changed during the recording, and when (repeatable)")
        p.add_argument("--follow-limit", action="store_true",
                       help="take the limit of every row from the recording (it was changed during it)")
        p.add_argument("--assume-mode", choices=["auto", "manual"],
                       help="the mode, for a recording in an older format that does not say")
        p.add_argument("--jitter", metavar="card|MS", default="card",
                       help="the random part of a cooldown: 'card' (default) ends a cooldown the "
                            "recording also has where the recording's motor restarted, and gives "
                            "the others half of cooldown_random_ms; a number gives every cooldown "
                            "that many ms")
        for name in ("dev0-ms", "pre-steps", "seed-state", "seed-baseline", "seed-arousal",
                     "seed-sustained-ms", "seed-near-ago-ms"):
            p.add_argument("--" + name, help=argparse.SUPPRESS)
        if what_if:
            p.add_argument("--limit", metavar="N", help="short for --set sensitivity_threshold=N")
            p.add_argument("--gate", metavar="N", help="short for --set arousal_peak_min_amplitude=N")
            p.add_argument("--boost", metavar="on|off", help="short for --set od_clench_arousal_boost=...")
            p.add_argument("--od-mode", metavar="auto|rhythmic|sustained|series", help="short for --set od_mode=...")
            p.add_argument("--vibration-mode", metavar="ramp_stop|depletion|enhancement|pattern|tide|staircase|heartbeat|surge",
                           help="short for --set vibration_mode=...")
            p.add_argument("--all-auto", action="store_true",
                           help="replay the whole recording in automatic mode, whatever mode it was in")
            p.add_argument("--strict", action="store_true",
                           help="refuse a damaged file, as `check` does, instead of reading it with "
                                "repairs")

    p = sub.add_parser("check", help="does the replay give what the device recorded? (do this first)")
    common(p, what_if=False)
    p = sub.add_parser("run", help="what would the device have done with other settings?")
    common(p)
    p.add_argument("--rows", metavar="FILE", help="also write every replayed row to this CSV file")
    p = sub.add_parser("sweep", help="try a range of values of one or more settings")
    common(p)
    p.add_argument("--vary", action="append", required=True, metavar="SETTING=A,B,C|FIRST:LAST:STEP",
                   help="the setting to vary and its values (repeatable: every combination is run)")
    p.add_argument("--csv", metavar="FILE", help="also write the table of every stop to this file")
    p.add_argument("--no-details", action="store_true", help="only the summary table")
    p = sub.add_parser("report", help="a page with charts of the recording and the replay")
    common(p)
    p.add_argument("-o", "--output", default="replay-report.html", metavar="FILE.html")
    sub.add_parser("settings", help="list the settings a replay can change")
    sub.add_parser("version", help="say which control code this tool runs")

    args = parser.parse_args(argv)
    if not args.command:
        parser.print_help()
        return 2
    try:
        if getattr(args, "jitter", "card") != "card":
            try:
                int(args.jitter)
            except ValueError:
                raise ReplayError("--jitter %s: expected 'card' or a number of ms" % args.jitter)
        if getattr(args, "follow_limit", False) and (
            getattr(args, "limit", None) is not None
            or any(item.lower().startswith("sensitivity_threshold=") for item in args.set or [])
            or any(item.lower().startswith("sensitivity_threshold=") for item in getattr(args, "vary", None) or [])
        ):
            raise ReplayError("--follow-limit takes the limit from the recording: it cannot be set "
                              "or varied in the same run")
        info = Info(build())
        handler = {"check": cmd_check, "run": cmd_run, "sweep": cmd_sweep, "report": cmd_report,
                   "settings": cmd_settings, "version": cmd_version}[args.command]
        return handler(args, info)
    except ReplayError as error:
        print("replay: " + str(error), file=sys.stderr)
        return 2
    except BrokenPipeError:
        return 0


if __name__ == "__main__":
    sys.exit(main())
