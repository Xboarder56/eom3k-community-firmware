"""Reading a damaged or older recording: what replay.py does for `run`, `sweep` and `report`.

A card that was pulled, a power cut, an appended file or a copy saved by another program leaves
lines a strict reading refuses. Here every such line is repaired or skipped and counted, and the
file is split where the device restarted or stopped writing for a while. Each part (segment) is
then replayed on its own, from a fresh start, as a file is from its first row.

web/src/lib.js (loadRecording with strict false) reads a file the same way, line for line; the
tests hold the two to the same rows, notes and counts. Change both together.

What is repaired (the row is kept):
  - a byte-order mark, Windows or old Mac line ends, spaces around fields (as a strict reading);
  - commas at the end of a line beyond the header's columns;
  - NUL (0x00) and 0xFF bytes at either end of a line (FAT pre-allocation);
  - a header in another order or case, with columns this tool does not know (ignored);
  - no header at all, when the rows have the 6, 12 or 13 fields of a recording.
What is skipped (the line is left out, its number listed):
  - empty lines, lines with garbage bytes, lines far too long to be a row;
  - lines with too few or too many fields (the last line of a file cut short among them);
  - fields that are not whole numbers, detect_mode_used not R or S, values the device never
    writes;
  - a row that repeats an earlier one, a row whose time does not fit its neighbours;
  - a header repeated mid-file (it starts a new segment), and everything after a header with
    other columns.
Where the file is split:
  - the time goes backwards (the device restarted, or two recordings were joined);
  - the time jumps by more than GAP_MS (rows are missing);
  - a header repeated mid-file, where the time starts again (another recording appended).
What is refused: a file larger than MAX_FILE_BYTES, a file whose header lacks a column the
replay needs (a CSV saved by an app or a monitor with other column names), a file in which no two
rows in a row can be read.
"""
import collections
import os
import re

MAX_FILE_BYTES = 32 * 1024 * 1024  # about 6 hours of recording (about 2.2 MB in 25 minutes)
MAX_LINE = 1024  # a row is under 120 characters; a line longer than this is garbage
GAP_MS = 5000  # a longer step between rows splits the file (the device's save stalls: < 0.5 s)
RESTART_BAND_MS = 2000  # where the time went backwards, the next part is drawn this far after
DUP_WINDOW = 4096  # a row equal to one of the last this many rows is a duplicate
LINES_LISTED = 5
SNIFF_LINES = 50

# What a tolerant reading can skip, in the order the summary lists it.
SKIPS = (
    ("empty", "empty line"),
    ("garbage", "NUL or other garbage bytes"),
    ("long", "a line far too long to be a row"),
    ("fields", "too few or too many fields"),
    ("cut", "the last line, cut short"),
    ("number", "a field that is not a whole number"),
    ("mode_letter", "detect_mode_used not R or S"),
    ("range", "a value outside what the device writes"),
    ("duplicate", "a repeat of an earlier row"),
    ("time", "a time that does not fit the rows around it"),
    ("header", "a header line repeated mid-file"),
    ("other_format", "after a header with other columns"),
    ("short", "too few rows between two breaks to replay"),
)
REPAIRS = (
    ("trailing", "commas at the end of the line removed"),
    ("trimmed", "NUL or 0xFF bytes at the ends of the line removed"),
)
SKIP_KEYS = [key for key, _ in SKIPS]
REASONS = dict(SKIPS + REPAIRS)

_BAD_CHAR = re.compile(r"[^\x20-\x7e]")
_INT = re.compile(r"[+-]?[0-9]{1,12}")
_LINE_END = re.compile(r"\r\n|\r|\n")
_TRIM = "\x00\xff \t"


class Segment:
    """Rows first..end-1 of a recording, replayed from a fresh start.
    why: "start", "restart" (the time went backwards), "gap" (a long step forward) or "appended"
    (a header repeated mid-file). step_ms: the step from the previous segment's last row, as
    recorded. offset: added to the recorded times to draw this segment after the one before."""

    def __init__(self, first, end, why="start", step_ms=0, offset=0, line=0):
        self.first = first
        self.end = end
        self.why = why
        self.step_ms = step_ms
        self.offset = offset
        self.line = line

    def label(self):
        if self.why == "restart":
            return "device restarted"
        if self.why == "appended":
            return "another recording appended"
        if self.why == "gap":
            return "gap %d s" % round(self.step_ms / 1000.0)
        return ""


class _Skip(Exception):
    def __init__(self, key):
        Exception.__init__(self, key)
        self.key = key


def _count(repairs, key, line):
    entry = repairs.setdefault(key, [0, []])
    entry[0] += 1
    if len(entry[1]) < LINES_LISTED:
        entry[1].append(line)


def _fields(line):
    return [field.strip() for field in line.split(",")]


def _int(text):
    if not _INT.fullmatch(text):
        raise _Skip("number")
    return int(text)


def _is_header(fields):
    return bool(re.search(r"[A-Za-z_]", fields[0]))


def _is_repeated_header(fields, info):
    """A header line in the middle of the file: three or more of the device's column names."""
    return _is_header(fields) and sum(1 for name in fields if name.lower() in info.columns) >= 3


# The first row's "recording_start=<version>" (2.1.1-dev.17 and later): the firmware that wrote the
# recording. Not an event: never given to the control code, never "unknown".
START_PREFIX = "recording_start="
# A plugin's pulses of the motor output (2.1.3): "pulse=100/50", "pulse=0" at their end. The motor
# column has the speed of their time on, which is what automatic mode worked out: nothing to replay.
PULSE_PREFIX = "pulse="
# Events of later firmware that this tool knows to leave out without a note (the control code of an
# older tree has no marker for them): "series" marks an orgasm report of the series rule.
QUIET_EVENTS = ("series",)
# The settings and plugins in a recording (2.1.3): RecordedSettings.
COUNT_PREFIX = "settings="
SETTING_PREFIX = "set:"
PLUGIN_PREFIX = "plugin:"
QUIET_PREFIXES = (PULSE_PREFIX, COUNT_PREFIX, SETTING_PREFIX, PLUGIN_PREFIX)
_SETTING = re.compile(r"set:([A-Za-z0-9_]+)=(-?[0-9]{1,10})")
_COUNT = re.compile(r"settings=([0-9]{1,4})")


class RecordedSettings:
    """The settings a recording names in its events column (include/util/recording_settings.h), read
    row by row: "settings=<n>" and then n "set:<key>=<value>" on its first rows, the values at its
    start; every later one is a change, on the row it counts from.

    The first rows have at least one each until the list is whole. So the list ends at n names or at
    the first row without one, and a change later in the file is not taken for a value of the start
    where a damaged row left a hole in the list."""

    def __init__(self, info):
        self.info = info
        self.start = {}  # key -> text, as the host program takes it ("true", "false" or a number)
        self.changes = []  # (row, key, text), in the file's order
        self.listed = 0  # settings of the first list that were read, unknown ones included
        self.expected = None  # how many it should have; None: the file does not say
        self.unknown = set()  # keys this firmware does not have
        self.plugins = []  # "name version" of each plugin that was loaded
        self._keys = None  # the keys of the list being read; None: none is
        self._row = 0  # where that list begins
        self._count = None
        self._first = True  # it is the recording's first

    def read(self, row, text):
        """The events column of row number `row`, for every row in order."""
        if self._keys is None and SETTING_PREFIX not in text and COUNT_PREFIX not in text \
                and PLUGIN_PREFIX not in text:
            return
        began = found = False
        for name in text.split("|"):
            if name.startswith(COUNT_PREFIX):
                match = _COUNT.fullmatch(name)
                self._begin(row, int(match.group(1)) if match else None)
                began = True
            elif name.startswith(SETTING_PREFIX):
                if row == 0 and not self.listed and self._keys is None:
                    self._begin(row, None)  # the row with settings=<n> is lost
                found = True
                self._setting(row, name)
            elif name.startswith(PLUGIN_PREFIX):
                self.plugins.append(name[len(PLUGIN_PREFIX):].replace("=", " ", 1).strip())
        if not found and not began:
            self._keys = None

    def _begin(self, row, count):
        # A second list is that of another recording appended to the file: changes, for the replay.
        self._first = not self.start and not self.changes and row == 0
        self._keys, self._row, self._count = set(), row, count
        if self._first:
            self.expected = count

    def _setting(self, row, name):
        match = _SETTING.fullmatch(name)
        if not match:
            return
        key, number = match.group(1), int(match.group(2))
        spec = self.info.settings.get(key)
        text = str(number)
        if spec is None:
            self.unknown.add(key)
        elif spec[0] == "string":
            return
        elif spec[0] == "bool":
            if number not in (0, 1):
                return
            text = "true" if number else "false"
        elif not spec[2] <= number <= spec[3]:
            return
        in_list = self._keys is not None and key not in self._keys and (
            self._count is None or len(self._keys) < self._count)
        if in_list:
            self._keys.add(key)
            if self._first:
                self.listed += 1
        if spec is None:
            return
        if in_list and self._first:
            self.start[key] = text
        else:
            self.changes.append((self._row if in_list else row, key, text))

    def whole(self):
        """Whether the file has all settings of its start."""
        return self.expected is not None and self.listed >= self.expected

    def before(self, row):
        """{key: text} of the changes before this row."""
        return {key: text for at, key, text in self.changes if at < row}

    def names(self):
        """{row: ["set:<key>=<value>", ...]} of the changes, for the host program."""
        out = {}
        for row, key, text in self.changes:
            out.setdefault(row, []).append("%s%s=%s" % (SETTING_PREFIX, key, text))
        return out


def rows_text(rec, info, first, end, offset):
    """The rows first..end-1 as the host program reads them, with `offset` taken off the times."""
    out = [info.header]
    changed = rec.settings.names()
    for i in range(first, end):
        names = list(rec.events[i]) + changed[i] if i in changed else rec.events[i]
        out.append(
            "%d,%d,%d,%d,%d,%d,%d,%s,%d,%d,%d,%d,%s" % (
                rec.ms[i] - offset, rec.pressure[i], rec.avg[i], rec.arousal[i], rec.motor[i],
                rec.threshold[i], rec.state[i], rec.mode_used[i], rec.baseline[i],
                rec.sustained[i], rec.peaks[i], rec.interval[i], "|".join(names),
            )
        )
    return ("\n".join(out) + "\n").encode()


def event_names(text, known, unknown_events):
    """The events of a row's events column that the control code knows, and the firmware version a
    recording_start token names (or None). Others are counted in unknown_events, but not settings and
    plugins (RecordedSettings)."""
    names, version = [], None
    for name in text.split("|"):
        if name.startswith(START_PREFIX):
            version = name[len(START_PREFIX):]
        elif name in known:
            names.append(name)
        elif name not in QUIET_EVENTS and not name.startswith(QUIET_PREFIXES):
            unknown_events[name] = unknown_events.get(name, 0) + 1
    return tuple(names), version


def _layout(fields, info):
    """{column: index} of the known columns of a header, and the names of the others."""
    index, other = {}, []
    for k, name in enumerate(fields):
        lowered = name.lower()
        if lowered in info.columns and lowered not in index:
            index[lowered] = k
        elif name:
            other.append(name)
    return index, other


def _kind(index, info):
    columns = info.columns
    if all(name in index for name in columns):
        return "full"
    if all(name in index for name in columns[:12]):
        return "no events column"
    if all(name in index for name in columns[:6]):
        return "readings only"
    return None


def _clean(raw_line):
    """The line with garbage at its ends removed: (text, trimmed, problem key or None)."""
    text = raw_line.strip(_TRIM)
    trimmed = text != raw_line.strip(" \t")
    if not text:
        return "", trimmed, "garbage" if trimmed else "empty"
    if len(text) > MAX_LINE:
        return "", trimmed, "long"
    if _BAD_CHAR.search(text):
        return text, trimmed, "garbage"
    return text, trimmed, None


def _binary(line):
    text, _, problem = _clean(line)
    return problem == "long" or (problem == "garbage" and text != "")


def load_tolerant(path, info, assume_mode, Recording, ReplayError, bad_format):
    try:
        size = os.path.getsize(path)
        if size > MAX_FILE_BYTES:
            raise ReplayError(
                "%s is %.0f MB: larger than any recording (%d MB at most; an hour of recording "
                "is about 5 MB). Is it the right file?" % (path, size / 1e6, MAX_FILE_BYTES // 2 ** 20)
            )
        with open(path, "rb") as handle:
            raw = handle.read(MAX_FILE_BYTES + 1)
    except OSError as error:
        raise ReplayError("cannot read %s: %s" % (path, error.strerror or error))
    return read_tolerant(raw, path, info, assume_mode, Recording, ReplayError, bad_format)


def read_tolerant(raw, path, info, assume_mode, Recording, ReplayError, bad_format):
    if len(raw) > MAX_FILE_BYTES:
        raise ReplayError("%s is larger than any recording (%d MB at most)" % (path, MAX_FILE_BYTES // 2 ** 20))
    if raw.startswith(b"\xef\xbb\xbf"):
        raw = raw[3:]
    lines = _LINE_END.split(raw.decode("latin-1"))
    if lines and lines[-1] == "":
        lines.pop()
    while lines and not lines[-1].strip(" \t"):
        lines.pop()  # blank lines at the end, as a strict reading
    repairs = {}
    notes = []
    columns = info.columns

    # Not text at all (an image, an archive): most of the first lines are garbage. (Lines of only
    # NULs or 0xFF are not counted: the device's own damage, read as skipped lines.)
    sample = lines[:200]
    if sample and sum(1 for line in sample if _binary(line)) * 2 > len(sample):
        raise ReplayError("%s: not a recording: the file is not text (most of its first lines are "
                          "binary data, or far too long to be rows)." % path)

    # The header: the first line that is not garbage. Without one, the rows' width says the layout.
    at = 0
    while at < len(lines):
        text, _, problem = _clean(lines[at])
        if problem is None:
            break
        _count(repairs, problem, at + 1)
        at += 1
    if at >= len(lines):
        if not repairs:
            raise bad_format(path, "", info)
        raise ReplayError("%s: not a recording: no line of it can be read (%s)." % (
            path, _skips_text(repairs)))
    first = _fields(lines[at])
    while len(first) > 1 and not first[-1]:
        first.pop()
    if _is_header(first):
        index, other = _layout(first, info)
        kind = _kind(index, info)
        if kind is None:
            if "millis" not in index and len(index) < 2:
                raise bad_format(path, lines[at], info)
            missing = [name for name in columns[:6] if name not in index]
            raise ReplayError(
                "%s: the columns %s are missing, so the replay cannot read it. A CSV saved by the "
                "monitor or an app can be read if it has the recording's columns under the same "
                "names (%s); this tool does not guess other names." % (
                    path, ", ".join(missing), ", ".join(columns[:6]))
            )
        width = len(first)
        lowered = [name.lower() for name in first]
        if [name for name in lowered if name in index] != [name for name in columns if name in index]:
            notes.append("The header has the columns in another order: they are read by name.")
        elif any(name != low and low in index for name, low in zip(first, lowered)):
            notes.append("The header's column names are in another case: read as the device's.")
        if other:
            notes.append("Columns this tool does not know were ignored: %s." % ", ".join(other[:8]))
        body_from = at + 1
    else:
        # No header: rows of 6, 12 or 13 fields, mostly numbers.
        widths = {}
        sample = 0
        k = at
        while k < len(lines) and sample < SNIFF_LINES:
            text, _, problem = _clean(lines[k])
            k += 1
            if problem:
                continue
            fields = _fields(text)
            given = len(fields)
            while len(fields) > 1 and not fields[-1]:
                fields.pop()
            width = len(fields)
            if width == 12 and given >= 13:
                width = 13  # the events column, empty
            numeric = sum(1 for field in fields[:12] if _INT.fullmatch(field))
            if numeric >= min(len(fields), 12) - 1:
                widths[width] = widths.get(width, 0) + 1
            sample += 1
        width = max(widths, key=lambda n: (widths[n], n)) if widths else 0
        if width not in (6, 12, 13) or widths[width] * 10 < sample * 8:
            raise bad_format(path, lines[at], info)
        index = {name: k for k, name in enumerate(columns[:width])}
        kind = _kind(index, info)
        notes.append(
            "The file has no header line: its rows have %d fields, so they are read as the "
            "device's first %d columns (%s ... %s). If the file is not a recording, the replay "
            "means nothing." % (width, width, columns[0], columns[width - 1])
        )
        body_from = at
    if kind != "full":
        if assume_mode is None:
            error = ReplayError(
                "%s: this recording is in an older format (%s; its columns end at \"%s\"). It "
                "does not say when automatic mode was on, so the replay cannot know who drove "
                "the motor. If you know, say so with --assume-mode auto or --assume-mode manual "
                "(for the whole file). The check is then limited to the columns the file has."
                % (path, kind, columns[{"no events column": 11, "readings only": 5}[kind]])
            )
            error.needs_mode = True
            raise error
        notes.insert(0,
            "Older format (%s): the mode is taken as %s for the whole file, and only the "
            "columns the file has can be checked." % (kind, assume_mode)
        )

    # The rows.
    rows = []  # (line, ms, values, names, raw events, new recording)
    known = set(info.markers)
    unknown_events = {}
    versions = []
    wrapped = 0
    appended = False
    last_line = len(lines)
    stopped = False
    for number in range(body_from + 1, last_line + 1):
        raw_line = lines[number - 1]
        if stopped:
            if raw_line.strip(_TRIM):
                _count(repairs, "other_format", number)
            continue
        text, trimmed, problem = _clean(raw_line)
        if problem:
            _count(repairs, problem, number)
            continue
        fields = _fields(text)
        if _is_repeated_header(fields, info):
            while len(fields) > 1 and not fields[-1]:
                fields.pop()
            other_index, _ = _layout(fields, info)
            if _kind(other_index, info) == kind and len(fields) == width:
                index = other_index
                appended = True
                _count(repairs, "header", number)
            else:
                stopped = True
                _count(repairs, "other_format", number)
            continue
        trailing = False
        while len(fields) > width and not fields[-1]:
            fields.pop()
            trailing = True
        try:
            if len(fields) != width:
                raise _Skip("cut" if number == last_line else "fields")
            ms = _int(fields[index["millis"]])
            values = [_int(fields[index[name]]) for name in columns[1:6]]
            if kind != "readings only":
                state = _int(fields[index["detect_state"]])
                mode_used = fields[index["detect_mode_used"]]
                rest = [_int(fields[index[name]]) for name in columns[8:12]]
                if mode_used not in ("R", "S"):
                    raise _Skip("mode_letter")
            else:
                state, mode_used, rest = 0, "S", [-1, 0, 0, 0]
            if not 0 <= values[0] <= 4095 or not 0 <= values[3] <= 255 or not 0 <= state <= 3:
                raise _Skip("range")
        except _Skip as skip:
            if skip.key == "number" and number == last_line and len(fields) == width:
                skip.key = "cut"
            _count(repairs, skip.key, number)
            continue
        if trailing:
            _count(repairs, "trailing", number)
        if trimmed:
            _count(repairs, "trimmed", number)
        if ms >= 2 ** 31:
            ms -= 2 ** 32
            wrapped += 1
        event_text = fields[index["events"]] if kind == "full" else ""
        rows.append((number, ms, values, state, mode_used, rest, event_text, appended))
        appended = False

    # Time: repeats, rows out of place, restarts and gaps.
    kept = []  # (row, why, step)
    seen = {}
    order = collections.deque()
    previous = None
    count = len(rows)
    for k in range(count):
        row = rows[k]
        number, ms = row[0], row[1]
        if row[7]:
            seen.clear()
            order.clear()
        key = (ms, tuple(row[2]), row[3], row[4], tuple(row[5]), row[6])
        if key in seen:
            _count(repairs, "duplicate", number)
            continue
        seen[key] = True
        order.append(key)
        if len(order) > DUP_WINDOW:
            del seen[order.popleft()]
        why, step = None, 0
        if row[7] and previous is not None and not 0 <= ms - previous[1] <= GAP_MS:
            # A header mid-file and the time starts again: another recording appended. (A header
            # with the time carrying on is only skipped.)
            why = "appended"
            step = ms - previous[1]
        elif previous is not None:
            step = ms - previous[1]
            if not 0 <= step <= GAP_MS:
                after = rows[k + 1] if k + 1 < count else None
                # One row whose time breaks off while the next row carries on from the one
                # before it: a damaged time, not a restart or a gap.
                if (after is not None and 0 <= after[1] - previous[1] <= GAP_MS
                        and not 0 <= after[1] - ms <= GAP_MS):
                    _count(repairs, "time", number)
                    del seen[key]
                    order.pop()
                    continue
                why = "restart" if step < 0 else "gap"
        kept.append((row, why, step))
        previous = row

    # Segments; a part of fewer than two rows is left out, and the breaks around it merge.
    parts = []
    for row, why, step in kept:
        if why or not parts:
            parts.append([why or "start", step, [row]])
        else:
            parts[-1][2].append(row)
    merged = []
    for why, step, part_rows in parts:
        if len(part_rows) < 2:
            for row in part_rows:
                _count(repairs, "short", row[0])
            continue
        if merged:
            before = merged[-1][2][-1]
            step = part_rows[0][1] - before[1]
            if why != "appended":
                why = "restart" if step < 0 else "gap" if step > GAP_MS else None
            if why is None:
                merged[-1][2].extend(part_rows)
                continue
        else:
            why = "start"
        merged.append([why, step, part_rows])
    total = sum(len(part[2]) for part in merged)
    if total < 2:
        raise ReplayError("%s: the recording has fewer than two rows that can be read%s" % (
            path, " (%s)" % _skips_text(repairs) if repairs else ""))

    rec = Recording()
    rec.path = path
    rec.kind = kind
    rec.read_lines = len(lines)
    rec.settings = RecordedSettings(info)
    offset = 0
    shown_end = None
    for why, step, part_rows in merged:
        first_ms = part_rows[0][1]
        if shown_end is not None and first_ms + offset <= shown_end:
            offset = shown_end + RESTART_BAND_MS - first_ms
        elif shown_end is None:
            offset = 0
        start = len(rec)
        for number, ms, values, state, mode_used, rest, event_text, _ in part_rows:
            names = ()
            rec.settings.read(len(rec), event_text)
            if event_text:
                names, version = event_names(event_text, known, unknown_events)
                if version is not None:
                    versions.append(version)
            pressure, avg, arousal, motor, threshold = values
            rec.ms.append(ms + offset)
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
        rec.segments.append(Segment(start, len(rec), why, step, offset, part_rows[0][0]))
        shown_end = rec.ms[-1]

    # The mode at the start of every segment.
    rec.notes.extend(notes)
    modes = ("mode_manual", "mode_auto", "mode_plugin")
    for k, seg in enumerate(rec.segments):
        i = seg.first
        if kind != "full":
            rec.events[i] = ("mode_" + assume_mode,)
            continue
        if any(name in modes for name in rec.events[i]):
            continue
        if k == 0:
            if assume_mode is None:
                error = ReplayError(
                    "%s: the first row does not name the mode (mode_manual or mode_auto in the "
                    "events column). Is the start of the file missing? If you know the mode at the "
                    "start, give it with --assume-mode auto or --assume-mode manual." % path
                )
                error.needs_mode = True
                raise error
            rec.events[i] = rec.events[i] + ("mode_" + assume_mode,)
            rec.notes.append("The first row names no mode: taken as %s." % assume_mode)
            continue
        current = None
        for j in range(i - 1, -1, -1):
            found = [name for name in rec.events[j] if name in modes]
            if found:
                current = found[-1]
                break
        rec.events[i] = rec.events[i] + (current or "mode_manual",)
        rec.notes.append(
            "The part from line %d (after: %s) names no mode at its first row: taken as %s, the "
            "mode in force before it." % (seg.line, seg.label(), (current or "mode_manual")[5:])
        )
    if wrapped:
        rec.notes.append(
            "%d row(s) at the start had a time just below 2^32 (an older test build): read as a time "
            "before 0." % wrapped
        )
    rec.recorded_version = versions[0] if versions else None
    if unknown_events:
        rec.notes.append(
            "Events this firmware version does not know were left out: %s. The recording may "
            "come from a newer firmware." % ", ".join(sorted(unknown_events))
        )
    firsts = set(seg.first for seg in rec.segments)
    gaps = [rec.ms[i] - rec.ms[i - 1] for i in range(1, len(rec))
            if i not in firsts and rec.ms[i] - rec.ms[i - 1] > 100]
    if gaps:
        rec.notes.append(
            "%d gap(s) of more than 100 ms between rows, the longest %d ms (the device was busy, "
            "for instance saving to the card). The control code counts such a step as 100 ms; "
            "the replay does the same." % (len(gaps), max(gaps))
        )
    rec.repairs = repairs

    rec.text = rows_text(rec, info, 0, len(rec), 0)
    for seg in rec.segments:
        seg.text = rec.text if len(rec.segments) == 1 else rows_text(rec, info, seg.first, seg.end, seg.offset)
    return rec


def _skips_text(repairs):
    return ", ".join("%d %s" % (repairs[key][0], REASONS[key]) for key in SKIP_KEYS if key in repairs)


def repair_summary(rec, clock):
    """The lines of "Read with repairs", or [] when the file needed none."""
    repairs = rec.repairs
    segments = rec.segments
    if not repairs and len(segments) <= 1:
        return []
    skipped = sum(repairs[key][0] for key in SKIP_KEYS if key in repairs)
    repaired = sum(repairs[key][0] for key, _ in REPAIRS if key in repairs)
    restarts = sum(1 for seg in segments if seg.why in ("restart", "appended"))
    gaps = sum(1 for seg in segments if seg.why == "gap")
    head = "Read with repairs: %d rows read, %d line(s) skipped" % (len(rec), skipped)
    if repaired:
        head += ", %d row(s) repaired" % repaired
    if restarts:
        head += ", %d restart(s)" % restarts
    if gaps:
        head += ", %d gap(s)" % gaps
    out = [head]
    for key, text in SKIPS + REPAIRS:
        if key in repairs:
            count, lines = repairs[key]
            out.append("  %s %d: %s (line%s %s%s)" % (
                "skipped" if key in SKIP_KEYS else "repaired", count, text,
                "s" if count > 1 else "", ", ".join(str(n) for n in lines),
                ", ..." if count > len(lines) else ""))
    if len(segments) > 1:
        out.append("  %d parts, each replayed from a fresh start:" % len(segments))
        for seg in segments:
            out.append("    %s-%s, %d rows%s" % (
                clock(rec.ms[seg.first]), clock(rec.ms[seg.end - 1]), seg.end - seg.first,
                "" if seg.why == "start" else " (from line %d, after: %s)" % (seg.line, seg.label())))
        if any(seg.offset for seg in segments):
            out.append("  Times after a restart are drawn %d s after the part before it, not as the "
                       "device's clock read them." % (RESTART_BAND_MS // 1000))
    return out
