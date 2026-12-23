/*
 * lib.js: what replay.py does around the control code, for the page: reading a recording and its
 * settings, the options of a run, reading the replayed rows, and the check that compares a
 * replay with its recording. Kept in step with tools/replay/replay.py by tools/replay/test_web.py,
 * which runs both on the same files and compares what they say.
 *
 * No DOM here: this file also runs under Node for the tests.
 */
var ReplayLib = (function () {
    "use strict";

    var EVENTS = ["edge", "orgasm", "denial", "permit"];
    var DETECTOR_EVENTS = ["edge", "orgasm"];
    var MODES = ["mode_manual", "mode_auto", "mode_plugin"];
    // The first row's "recording_start=<version>" (2.1.1-dev.17 and later): the firmware that wrote
    // the recording. Not an event: never given to the control code, never "unknown".
    var START_PREFIX = "recording_start=";
    // Events of later firmware left out without a note: "series" marks a report of the series rule.
    var QUIET_EVENTS = ["series"];
    // A plugin's pulses of the motor output (2.1.3), "pulse=100/50": the motor column has the speed of
    // their time on, so there is nothing to replay.
    var PULSE_PREFIX = "pulse=";
    // The settings and plugins in a recording (2.1.3): RecordedSettings.
    var COUNT_PREFIX = "settings=";
    var SETTING_PREFIX = "set:";
    var PLUGIN_PREFIX = "plugin:";
    var QUIET_PREFIXES = [PULSE_PREFIX, COUNT_PREFIX, SETTING_PREFIX, PLUGIN_PREFIX];

    /** The known events of an events column, and the version a recording_start token names. */
    function eventNames(text, markers, unknown) {
        var names = [], version = null;
        text.split("|").forEach(function (event) {
            if (event.indexOf(START_PREFIX) === 0) version = event.slice(START_PREFIX.length);
            else if (markers.indexOf(event) >= 0) names.push(event);
            else if (QUIET_EVENTS.indexOf(event) < 0 && !QUIET_PREFIXES.some(function (prefix) {
                return event.indexOf(prefix) === 0;
            })) unknown[event] = (unknown[event] || 0) + 1;
        });
        return { names: names, version: version };
    }

    /**
     * The settings a recording names in its events column, read row by row, as tolerant.py's
     * RecordedSettings: "settings=<n>" and n "set:<key>=<value>" on its first rows are the values at
     * its start, every later one is a change on the row it counts from. The list ends at n names or
     * at the first row without one.
     */
    function RecordedSettings(info) {
        this.info = info;
        this.start = {}; // key -> text, as the host program takes it
        this.changes = []; // [row, key, text], in the file's order
        this.listed = 0; // settings of the first list that were read, unknown ones included
        this.expected = null; // how many it should have; null: the file does not say
        this.unknown = {}; // keys this firmware does not have
        this.list = null; // the list being read: {keys, size, row, count, first}
    }

    /** The events column of row number `row`, for every row in order. */
    RecordedSettings.prototype.read = function (row, text) {
        if (!this.list && text.indexOf(SETTING_PREFIX) < 0 && text.indexOf(COUNT_PREFIX) < 0) return;
        var self = this, began = false, found = false;
        text.split("|").forEach(function (name) {
            if (name.indexOf(COUNT_PREFIX) === 0) {
                var count = /^settings=([0-9]{1,4})$/.exec(name);
                self.begin(row, count ? Number(count[1]) : null);
                began = true;
            } else if (name.indexOf(SETTING_PREFIX) === 0) {
                if (row === 0 && !self.listed && !self.list) self.begin(row, null); // settings=<n> is lost
                found = true;
                self.setting(row, name);
            }
        });
        if (!found && !began) this.list = null;
    };

    RecordedSettings.prototype.begin = function (row, count) {
        // A second list is that of another recording appended to the file: changes, for the replay.
        var first = row === 0 && !Object.keys(this.start).length && !this.changes.length;
        this.list = { keys: {}, size: 0, row: row, count: count, first: first };
        if (first) this.expected = count;
    };

    RecordedSettings.prototype.setting = function (row, name) {
        var match = /^set:([A-Za-z0-9_]+)=(-?[0-9]{1,10})$/.exec(name);
        if (!match) return;
        var key = match[1], number = Number(match[2]);
        var has = Object.prototype.hasOwnProperty;
        var spec = has.call(this.info.settings, key) ? this.info.settings[key] : null;
        var text = String(number);
        if (!spec) this.unknown[key] = true;
        else if (spec.kind === "string") return;
        else if (spec.kind === "bool") {
            if (number !== 0 && number !== 1) return;
            text = number ? "true" : "false";
        } else if (!(number >= spec.low && number <= spec.high)) return;
        var list = this.list;
        var inList = list !== null && !has.call(list.keys, key) && (list.count === null || list.size < list.count);
        if (inList) {
            list.keys[key] = true;
            list.size++;
            if (list.first) this.listed++;
        }
        if (!spec) return;
        if (inList && list.first) this.start[key] = text;
        else this.changes.push([inList ? list.row : row, key, text]);
    };

    /** Whether the file has all settings of its start. */
    RecordedSettings.prototype.whole = function () {
        return this.expected !== null && this.listed >= this.expected;
    };

    /** {row: ["set:<key>=<value>", ...]} of the changes, for the host program. */
    RecordedSettings.prototype.names = function () {
        var out = {};
        this.changes.forEach(function (change) {
            (out[change[0]] = out[change[0]] || []).push(SETTING_PREFIX + change[1] + "=" + change[2]);
        });
        return out;
    };

    /** One line when the recording names another firmware than the replay's; null otherwise. */
    function versionNote(rec, own) {
        if (rec.recordedVersion === null || !own || rec.recordedVersion === own) return null;
        return "Recorded with firmware " + rec.recordedVersion + "; this replay runs " + own + ". Results may differ.";
    }
    // As in replay.py: see compare().
    var SETTLE_MAX_MS = 30000;
    var SHIFT_ROWS = 2;
    var AROUSAL_TOLERANCE = 3;
    var BASELINE_TOLERANCE = 2;
    var MOTOR_TOLERANCE = 1;
    var NONE = Object.freeze([]);

    /** A problem with the files or values given: shown as it is. */
    function ReplayError(message) {
        this.name = "ReplayError";
        this.message = message;
    }
    ReplayError.prototype = Object.create(Error.prototype);

    // ---- numbers as Python prints them (the check's lines are compared with replay.py's) ----

    /** x with one decimal, a tie going to the even digit ("%.1f"). x >= 0. */
    function fixed1(x) {
        var quarters = x * 4;
        if (Number.isInteger(quarters) && quarters % 2 !== 0) {
            // Exactly between two: x is n.25 or n.75.
            var low = Math.floor(x * 10);
            return ((low % 2 === 0 ? low : low + 1) / 10).toFixed(1);
        }
        return x.toFixed(1);
    }

    /** Rounded to a whole number, a tie going to the even one. */
    function round(x) {
        var low = Math.floor(x);
        if (x - low === 0.5) return low % 2 === 0 ? low : low + 1;
        return Math.round(x);
    }

    /** A time in the recording: minutes:seconds.tenths. */
    function clock(ms) {
        var sign = ms < 0 ? "-" : "";
        ms = Math.abs(ms);
        var seconds = fixed1((ms % 60000) / 1000);
        return sign + Math.floor(ms / 60000) + ":" + (seconds.length < 4 ? "0" + seconds : seconds);
    }

    function toInt(text) {
        var trimmed = text.trim();
        if (!/^[+-]?\d+$/.test(trimmed)) {
            throw new RangeError("\"" + trimmed.slice(0, 20) + "\" is not a whole number");
        }
        return Number(trimmed);
    }

    // ---- what the compiled firmware files say (the host program's `info`) ----

    function parseInfo(text, controlNames) {
        var info = {
            header: "", columns: [], markers: [], enums: {}, states: {},
            settings: {}, // key -> {kind, def, low, high}
            keys: [],
            controlKeys: [],
        };
        text.split("\n").forEach(function (line) {
            var space = line.indexOf(" ");
            if (space < 0) return;
            var kind = line.slice(0, space);
            var rest = line.slice(space + 1);
            var parts = rest.split(" ");
            if (kind === "header") info.header = rest;
            else if (kind === "marker") info.markers.push(parts[1]);
            else if (kind === "enum") {
                (info.enums[parts[0]] = info.enums[parts[0]] || {})[parts[1]] = parseInt(parts[2], 10);
            } else if (kind === "state") info.states[parseInt(parts[0], 10)] = parts[1];
            else if (kind === "setting") {
                info.keys.push(parts[0]);
                info.settings[parts[0]] = parts[1] === "string"
                    ? { kind: "string", def: null, low: null, high: null }
                    : { kind: parts[1], def: parseInt(parts[2], 10), low: parseInt(parts[3], 10), high: parseInt(parts[4], 10) };
            }
        });
        info.columns = info.header.split(",");
        info.controlKeys = info.keys.filter(function (key) {
            return controlNames.indexOf(key) >= 0;
        });
        if (info.columns.length !== 13 || !info.keys.length) {
            throw new Error("the control code did not describe itself as expected");
        }
        return info;
    }

    // ---- reading a recording ----

    function Recording() {
        this.name = "";
        this.kind = "full"; // full, or "no events column", "readings only"
        this.recordedVersion = null; // recording_start=<version> of the first row, if it has one
        this.settings = null; // RecordedSettings: the settings the file names
        this.count = 0;
        this.ms = null;
        this.pressure = null;
        this.avg = null;
        this.arousal = null;
        this.motor = null;
        this.threshold = null;
        this.state = null;
        this.modeUsed = null; // "R" or "S" per row, as character codes
        this.baseline = null;
        this.sustained = null;
        this.peaks = null;
        this.interval = null;
        this.events = []; // per row: array of names (NONE for none)
        this.notes = [];
        this.text = null; // Uint8Array: the rows as the host program reads them
        // Parts replayed one at a time, each from a fresh start (a restart or a long gap in the
        // file ends one). A file read strictly is one part.
        this.segments = [];
        this.repairs = {}; // what a tolerant reading repaired or skipped: key -> [count, [lines]]
        this.readLines = 0;
    }

    /** [[row, name]] of the events with one of these names. */
    function eventRows(events, names) {
        var out = [];
        for (var i = 0; i < events.length; i++) {
            var row = events[i];
            if (row === NONE) continue;
            for (var k = 0; k < row.length; k++) {
                if (names.indexOf(row[k]) >= 0) out.push([i, row[k]]);
            }
        }
        return out;
    }

    Recording.prototype.eventRows = function (names) {
        return eventRows(this.events, names);
    };

    Recording.prototype.marks = function () {
        var out = [];
        for (var i = 0; i < this.events.length; i++) {
            var row = this.events[i];
            for (var k = 0; k < row.length; k++) {
                if (row[k].indexOf("mark") === 0 || row[k] === "calibration") out.push([i, row[k]]);
            }
        }
        return out;
    };

    /** [[first row, mode name]] for each stretch of one mode. */
    Recording.prototype.modes = function () {
        var out = [];
        for (var i = 0; i < this.events.length; i++) {
            var row = this.events[i];
            for (var k = 0; k < row.length; k++) {
                if (MODES.indexOf(row[k]) >= 0 && (!out.length || out[out.length - 1][1] !== row[k].slice(5))) {
                    out.push([i, row[k].slice(5)]);
                }
            }
        }
        return out;
    };

    /** Per row: 0 manual, 1 auto, 2 plugin. */
    Recording.prototype.modeAt = function () {
        var out = new Uint8Array(this.count);
        var current = 0;
        for (var i = 0; i < this.count; i++) {
            var row = this.events[i];
            for (var k = 0; k < row.length; k++) {
                var at = MODES.indexOf(row[k]);
                if (at >= 0) current = at;
            }
            out[i] = current;
        }
        return out;
    };

    function badFormat(name, firstLine, info) {
        var text = firstLine.trim();
        var hint;
        if (!text) hint = "The file is empty.";
        else if (/^[\d\s,.-]+$/.test(text)) {
            hint = "The file has no header line: it is not a recording as the device wrote it.";
        } else if (/^[{[]/.test(text)) hint = "This is a JSON file, not a recording.";
        else if (text.indexOf("pressure") >= 0 && text.split(",")[0].indexOf("millis") < 0) {
            hint = "The columns are not those of an SD-card recording (a file saved by an app or a " +
                "monitor has other columns).";
        } else hint = "The first line is not the header of a recording.";
        return new ReplayError(
            name + ": not a recording this page can read. " + hint + "\n  expected first line: " +
            info.columns.join(",") + "\n  found:               " + (text.slice(0, 200) || "(nothing)")
        );
    }

    /**
     * data: the file's bytes (Uint8Array) or its text. assumeMode: null, "auto" or "manual", for
     * a file that does not say which mode it was in. options.strict false: repair or skip damaged
     * lines and split the file at restarts and long gaps (loadTolerant) instead of refusing it.
     */
    function loadRecording(data, name, info, assumeMode, options) {
        if (options && options.strict === false) return loadTolerant(data, name, info, assumeMode);
        var raw = typeof data === "string" ? data : new TextDecoder("utf-8").decode(data);
        if (raw.charCodeAt(0) === 0xfeff) raw = raw.slice(1);
        var lines = raw.split(/\r\n|\r|\n/);
        if (lines.length && lines[lines.length - 1] === "") lines.pop();
        if (!lines.length) throw badFormat(name, "", info);
        var columns = info.columns;
        var found = lines[0].trim().split(",").map(function (column) {
            return column.trim();
        });
        var same = function (count) {
            return found.length === count && found.every(function (column, k) {
                return column === columns[k];
            });
        };
        var rec = new Recording();
        rec.name = name;
        rec.settings = new RecordedSettings(info);
        if (same(13)) rec.kind = "full";
        else if (same(12)) rec.kind = "no events column";
        else if (same(6)) rec.kind = "readings only";
        else throw badFormat(name, lines[0], info);
        if (rec.kind !== "full") {
            if (!assumeMode) {
                var error = new ReplayError(
                    name + ": this recording is in an older format (" + rec.kind + "; its columns end at \"" +
                    found[found.length - 1] + "\"). It does not say when automatic mode was on, so the " +
                    "replay cannot know who drove the motor. If you know, choose the mode under " +
                    "\"Mode at the start\" (it is taken for the whole file). The check is then limited " +
                    "to the columns the file has."
                );
                error.needsMode = true;
                throw error;
            }
            rec.notes.push(
                "Older format (" + rec.kind + "): the mode is taken as " + assumeMode +
                " for the whole file, and only the columns the file has can be checked."
            );
        }
        var width = found.length;
        var body = lines.slice(1);
        while (body.length && !body[body.length - 1].trim()) body.pop();
        var n = body.length;
        var ms = new Float64Array(n);
        var pressure = new Uint16Array(n);
        var avg = new Int32Array(n);
        var arousal = new Int32Array(n);
        var motor = new Uint8Array(n);
        var threshold = new Int32Array(n);
        var state = new Uint8Array(n);
        var modeUsed = new Uint8Array(n);
        var baseline = new Int32Array(n);
        var sustained = new Int32Array(n);
        var peaks = new Int32Array(n);
        var interval = new Int32Array(n);
        var events = new Array(n);
        var unknown = {};
        var wrapped = 0;
        var previous = null;
        var count = 0;
        for (var at = 0; at < n; at++) {
            var number = at + 2;
            var line = body[at];
            if (!line.trim()) throw new ReplayError(name + " line " + number + ": empty line inside the recording");
            var fields = line.split(",");
            var t, values, rowState = 0, used = "S", rest = [-1, 0, 0, 0];
            try {
                if (fields.length !== width) {
                    throw new RangeError(fields.length + " columns, expected " + width);
                }
                t = toInt(fields[0]);
                values = [toInt(fields[1]), toInt(fields[2]), toInt(fields[3]), toInt(fields[4]), toInt(fields[5])];
                if (width >= 12) {
                    rowState = toInt(fields[6]);
                    used = fields[7].trim();
                    if (used !== "R" && used !== "S") {
                        throw new RangeError("detect_mode_used is \"" + used + "\", expected R or S");
                    }
                    rest = [toInt(fields[8]), toInt(fields[9]), toInt(fields[10]), toInt(fields[11])];
                }
            } catch (problem) {
                if (!(problem instanceof RangeError)) throw problem;
                if (at === n - 1 && count > 0) {
                    rec.notes.push(
                        "The last line is cut short and was left out (the device was switched off " +
                        "while it was writing?)."
                    );
                    break;
                }
                throw new ReplayError(name + " line " + number + ": " + problem.message);
            }
            if (t >= 2147483648) {
                // Some 2.1.1 test builds wrote the first row's time as a number just below 2^32 (a
                // time before the start).
                t -= 4294967296;
                wrapped++;
            }
            if (previous !== null && t < previous) {
                throw new ReplayError(
                    name + " line " + number + ": the time goes backwards (" + t + " after " + previous +
                    "). Two recordings joined into one file? Replay them one at a time."
                );
            }
            previous = t;
            if (!(values[0] >= 0 && values[0] <= 4095) || !(values[3] >= 0 && values[3] <= 255) ||
                !(rowState >= 0 && rowState <= 3)) {
                throw new ReplayError(
                    name + " line " + number + ": a value is outside what the device writes (pressure " +
                    "0-4095, motor 0-255, detect_state 0-3)"
                );
            }
            var names = NONE;
            rec.settings.read(count, width === 13 ? fields[12].trim() : "");
            if (width === 13 && fields[12].trim()) {
                var found = eventNames(fields[12].trim(), info.markers, unknown);
                names = found.names.length ? found.names : NONE;
                if (found.version !== null && rec.recordedVersion === null) rec.recordedVersion = found.version;
            }
            ms[count] = t;
            pressure[count] = values[0];
            avg[count] = values[1];
            arousal[count] = values[2];
            motor[count] = values[3];
            threshold[count] = values[4];
            state[count] = rowState;
            modeUsed[count] = used.charCodeAt(0);
            baseline[count] = rest[0];
            sustained[count] = rest[1];
            peaks[count] = rest[2];
            interval[count] = rest[3];
            events[count] = names;
            count++;
        }
        if (count < 2) throw new ReplayError(name + ": the recording has fewer than two rows");
        rec.count = count;
        rec.ms = ms.subarray(0, count);
        rec.pressure = pressure.subarray(0, count);
        rec.avg = avg.subarray(0, count);
        rec.arousal = arousal.subarray(0, count);
        rec.motor = motor.subarray(0, count);
        rec.threshold = threshold.subarray(0, count);
        rec.state = state.subarray(0, count);
        rec.modeUsed = modeUsed.subarray(0, count);
        rec.baseline = baseline.subarray(0, count);
        rec.sustained = sustained.subarray(0, count);
        rec.peaks = peaks.subarray(0, count);
        rec.interval = interval.subarray(0, count);
        events.length = count;
        rec.events = events;
        var namesMode = events[0].some(function (event) {
            return MODES.indexOf(event) >= 0;
        });
        if (rec.kind !== "full") {
            events[0] = ["mode_" + assumeMode];
        } else if (!namesMode) {
            if (!assumeMode) {
                var missing = new ReplayError(
                    name + ": the first row does not name the mode (mode_manual or mode_auto in the " +
                    "events column). Is the start of the file missing? If you know the mode at the " +
                    "start, choose it under \"Mode at the start\"."
                );
                missing.needsMode = true;
                throw missing;
            }
            events[0] = events[0].concat(["mode_" + assumeMode]);
            rec.notes.push("The first row names no mode: taken as " + assumeMode + ".");
        }
        if (wrapped) {
            rec.notes.push(
                wrapped + " row(s) at the start had a time just below 2^32 (an older test build): read as a time " +
                "before 0."
            );
        }
        var unknownNames = Object.keys(unknown).sort();
        if (unknownNames.length) {
            rec.notes.push(
                "Events this firmware version does not know were left out: " + unknownNames.join(", ") +
                ". The recording may come from a newer firmware."
            );
        }
        var gaps = 0, longest = 0;
        for (var i = 1; i < count; i++) {
            var gap = rec.ms[i] - rec.ms[i - 1];
            if (gap > 100) {
                gaps++;
                if (gap > longest) longest = gap;
            }
        }
        if (gaps) {
            rec.notes.push(
                gaps + " gap(s) of more than 100 ms between rows, the longest " + longest + " ms (the device was busy, " +
                "for instance saving to the card). The control code counts such a step as 100 ms; " +
                "the replay does the same."
            );
        }
        rec.text = rowsText(rec, info, 0, count, 0);
        rec.segments = [new Segment(0, count)];
        rec.segments[0].text = rec.text;
        return rec;
    }

    // ---- reading a damaged or older recording (tools/replay/tolerant.py, line for line) ----

    var MAX_FILE_BYTES = 32 * 1024 * 1024;
    var MAX_LINE = 1024;
    var GAP_MS = 5000;
    var RESTART_BAND_MS = 2000;
    var DUP_WINDOW = 4096;
    var LINES_LISTED = 5;
    var SNIFF_LINES = 50;
    var SKIPS = [
        ["empty", "empty line"],
        ["garbage", "NUL or other garbage bytes"],
        ["long", "a line far too long to be a row"],
        ["fields", "too few or too many fields"],
        ["cut", "the last line, cut short"],
        ["number", "a field that is not a whole number"],
        ["mode_letter", "detect_mode_used not R or S"],
        ["range", "a value outside what the device writes"],
        ["duplicate", "a repeat of an earlier row"],
        ["time", "a time that does not fit the rows around it"],
        ["header", "a header line repeated mid-file"],
        ["other_format", "after a header with other columns"],
        ["short", "too few rows between two breaks to replay"],
    ];
    var REPAIRS = [
        ["trailing", "commas at the end of the line removed"],
        ["trimmed", "NUL or 0xFF bytes at the ends of the line removed"],
    ];
    var SKIP_KEYS = SKIPS.map(function (item) {
        return item[0];
    });
    var REASONS = {};
    SKIPS.concat(REPAIRS).forEach(function (item) {
        REASONS[item[0]] = item[1];
    });
    var BAD_CHAR = /[^\x20-\x7e]/;
    var INT = /^[+-]?[0-9]{1,12}$/;

    function Segment(first, end, why, stepMs, offset, line) {
        this.first = first;
        this.end = end;
        this.why = why || "start";
        this.stepMs = stepMs || 0;
        this.offset = offset || 0;
        this.line = line || 0;
        this.text = null;
    }

    /** As Python's round(): a tie goes to the even number. */
    function roundHalfEven(x) {
        var r = Math.round(x);
        if (Math.abs(x % 1) === 0.5 && r % 2 !== 0) r -= 1;
        return r;
    }

    Segment.prototype.label = function () {
        if (this.why === "restart") return "device restarted";
        if (this.why === "appended") return "another recording appended";
        if (this.why === "gap") return "gap " + roundHalfEven(this.stepMs / 1000) + " s";
        return "";
    };

    function Skip(key) {
        this.key = key;
    }

    function countRepair(repairs, key, line) {
        var entry = repairs[key] || (repairs[key] = [0, []]);
        entry[0]++;
        if (entry[1].length < LINES_LISTED) entry[1].push(line);
    }

    function trimSet(text, both) {
        return both ? text.replace(/^[\0ÿ \t]+/, "").replace(/[\0ÿ \t]+$/, "")
            : text.replace(/^[ \t]+/, "").replace(/[ \t]+$/, "");
    }

    function fieldsOf(line) {
        return line.split(",").map(function (field) {
            return field.trim();
        });
    }

    function intOf(text) {
        if (!INT.test(text)) throw new Skip("number");
        return Number(text);
    }

    function isHeader(fields) {
        return /[A-Za-z_]/.test(fields[0]);
    }

    function isRepeatedHeader(fields, info) {
        if (!isHeader(fields)) return false;
        var known = 0;
        fields.forEach(function (name) {
            if (info.columns.indexOf(name.toLowerCase()) >= 0) known++;
        });
        return known >= 3;
    }

    function layoutOf(fields, info) {
        var index = {}, other = [];
        fields.forEach(function (name, k) {
            var lowered = name.toLowerCase();
            if (info.columns.indexOf(lowered) >= 0 && !(lowered in index)) index[lowered] = k;
            else if (name) other.push(name);
        });
        return { index: index, other: other };
    }

    function kindOf(index, info) {
        var has = function (count) {
            for (var k = 0; k < count; k++) if (!(info.columns[k] in index)) return false;
            return true;
        };
        if (has(info.columns.length)) return "full";
        if (has(12)) return "no events column";
        if (has(6)) return "readings only";
        return null;
    }

    function cleanLine(rawLine) {
        var text = trimSet(rawLine, true);
        var trimmed = text !== trimSet(rawLine, false);
        if (!text) return { text: "", trimmed: trimmed, problem: trimmed ? "garbage" : "empty" };
        if (text.length > MAX_LINE) return { text: "", trimmed: trimmed, problem: "long" };
        if (BAD_CHAR.test(text)) return { text: text, trimmed: trimmed, problem: "garbage" };
        return { text: text, trimmed: trimmed, problem: null };
    }

    function popEmpty(fields, above) {
        var popped = false;
        while (fields.length > above && !fields[fields.length - 1]) {
            fields.pop();
            popped = true;
        }
        return popped;
    }

    function skipsText(repairs) {
        return SKIP_KEYS.filter(function (key) {
            return key in repairs;
        }).map(function (key) {
            return repairs[key][0] + " " + REASONS[key];
        }).join(", ");
    }

    function loadTolerant(data, name, info, assumeMode) {
        var bytes = typeof data === "string" ? new TextEncoder().encode(data) : data;
        if (bytes.length > MAX_FILE_BYTES) {
            throw new ReplayError(
                name + " is " + round(bytes.length / 1e6) + " MB: larger than any recording (" +
                (MAX_FILE_BYTES / 1048576) + " MB at most; an hour of recording is about 5 MB). Is it the right file?"
            );
        }
        if (bytes.length >= 3 && bytes[0] === 0xef && bytes[1] === 0xbb && bytes[2] === 0xbf) bytes = bytes.subarray(3);
        var lines = new TextDecoder("latin1").decode(bytes).split(/\r\n|\r|\n/);
        if (lines.length && lines[lines.length - 1] === "") lines.pop();
        while (lines.length && !trimSet(lines[lines.length - 1], false)) lines.pop();
        var repairs = {};
        var notes = [];
        var columns = info.columns;
        // Not text at all (an image, an archive): most of the first lines are garbage.
        var sample = lines.slice(0, 200), binary = 0;
        sample.forEach(function (line) {
            // (Lines of only NULs or 0xFF are not counted: the device's own damage, read as skipped lines.)
            var clean = cleanLine(line);
            if (clean.problem === "long" || (clean.problem === "garbage" && clean.text !== "")) binary++;
        });
        if (sample.length && binary * 2 > sample.length) {
            throw new ReplayError(name + ": not a recording: the file is not text (most of its first lines are binary data, or far too long to be rows).");
        }
        var at = 0, clean;
        while (at < lines.length) {
            clean = cleanLine(lines[at]);
            if (clean.problem === null) break;
            countRepair(repairs, clean.problem, at + 1);
            at++;
        }
        if (at >= lines.length) {
            if (!Object.keys(repairs).length) throw badFormat(name, "", info);
            throw new ReplayError(name + ": not a recording: no line of it can be read (" + skipsText(repairs) + ").");
        }
        var first = fieldsOf(lines[at]);
        popEmpty(first, 1);
        var index, kind, width, bodyFrom;
        if (isHeader(first)) {
            var layout = layoutOf(first, info);
            index = layout.index;
            kind = kindOf(index, info);
            if (kind === null) {
                if (!("millis" in index) && Object.keys(index).length < 2) throw badFormat(name, lines[at], info);
                var missing = columns.slice(0, 6).filter(function (column) {
                    return !(column in index);
                });
                throw new ReplayError(
                    name + ": the columns " + missing.join(", ") + " are missing, so the replay cannot read it. " +
                    "A CSV saved by the monitor or an app can be read if it has the recording's columns under " +
                    "the same names (" + columns.slice(0, 6).join(", ") + "); this page does not guess other names."
                );
            }
            width = first.length;
            var lowered = first.map(function (column) {
                return column.toLowerCase();
            });
            var inFile = lowered.filter(function (column) {
                return column in index;
            });
            var inOrder = columns.filter(function (column) {
                return column in index;
            });
            if (inFile.join(",") !== inOrder.join(",")) {
                notes.push("The header has the columns in another order: they are read by name.");
            } else if (first.some(function (column, k) {
                return column !== lowered[k] && lowered[k] in index;
            })) {
                notes.push("The header's column names are in another case: read as the device's.");
            }
            if (layout.other.length) {
                notes.push("Columns this tool does not know were ignored: " + layout.other.slice(0, 8).join(", ") + ".");
            }
            bodyFrom = at + 1;
        } else {
            var widths = {}, sample = 0, k = at;
            while (k < lines.length && sample < SNIFF_LINES) {
                clean = cleanLine(lines[k]);
                k++;
                if (clean.problem) continue;
                var fields = fieldsOf(clean.text);
                var given = fields.length;
                popEmpty(fields, 1);
                var rowWidth = fields.length === 12 && given >= 13 ? 13 : fields.length; // the events column, empty
                var numeric = 0;
                for (var f = 0; f < Math.min(fields.length, 12); f++) if (INT.test(fields[f])) numeric++;
                if (numeric >= Math.min(fields.length, 12) - 1) widths[rowWidth] = (widths[rowWidth] || 0) + 1;
                sample++;
            }
            width = 0;
            Object.keys(widths).forEach(function (key) {
                var n = Number(key);
                if (!width || widths[n] > widths[width] || (widths[n] === widths[width] && n > width)) width = n;
            });
            if ([6, 12, 13].indexOf(width) < 0 || widths[width] * 10 < sample * 8) throw badFormat(name, lines[at], info);
            index = {};
            columns.slice(0, width).forEach(function (column, n) {
                index[column] = n;
            });
            kind = kindOf(index, info);
            notes.push(
                "The file has no header line: its rows have " + width + " fields, so they are read as the " +
                "device's first " + width + " columns (" + columns[0] + " ... " + columns[width - 1] + "). If the " +
                "file is not a recording, the replay means nothing."
            );
            bodyFrom = at;
        }
        if (kind !== "full") {
            if (!assumeMode) {
                var error = new ReplayError(
                    name + ": this recording is in an older format (" + kind + "; its columns end at \"" +
                    columns[kind === "no events column" ? 11 : 5] + "\"). It does not say when automatic mode was " +
                    "on, so the replay cannot know who drove the motor. If you know, choose the mode under " +
                    "\"Mode at the start\" (it is taken for the whole file). The check is then limited to the " +
                    "columns the file has."
                );
                error.needsMode = true;
                throw error;
            }
            notes.unshift(
                "Older format (" + kind + "): the mode is taken as " + assumeMode +
                " for the whole file, and only the columns the file has can be checked."
            );
        }

        // The rows.
        var rows = [];
        var unknown = {};
        var wrapped = 0;
        var appended = false;
        var lastLine = lines.length;
        var stopped = false;
        var number, fieldsRow;
        for (number = bodyFrom + 1; number <= lastLine; number++) {
            var rawLine = lines[number - 1];
            if (stopped) {
                if (trimSet(rawLine, true)) countRepair(repairs, "other_format", number);
                continue;
            }
            clean = cleanLine(rawLine);
            if (clean.problem) {
                countRepair(repairs, clean.problem, number);
                continue;
            }
            fieldsRow = fieldsOf(clean.text);
            if (isRepeatedHeader(fieldsRow, info)) {
                popEmpty(fieldsRow, 1);
                var otherIndex = layoutOf(fieldsRow, info).index;
                if (kindOf(otherIndex, info) === kind && fieldsRow.length === width) {
                    index = otherIndex;
                    appended = true;
                    countRepair(repairs, "header", number);
                } else {
                    stopped = true;
                    countRepair(repairs, "other_format", number);
                }
                continue;
            }
            var trailing = popEmpty(fieldsRow, width);
            var t, values, state, used, rest;
            try {
                if (fieldsRow.length !== width) throw new Skip(number === lastLine ? "cut" : "fields");
                t = intOf(fieldsRow[index.millis]);
                values = [];
                for (var c = 1; c < 6; c++) values.push(intOf(fieldsRow[index[columns[c]]]));
                if (kind !== "readings only") {
                    state = intOf(fieldsRow[index.detect_state]);
                    used = fieldsRow[index.detect_mode_used];
                    rest = [];
                    for (c = 8; c < 12; c++) rest.push(intOf(fieldsRow[index[columns[c]]]));
                    if (used !== "R" && used !== "S") throw new Skip("mode_letter");
                } else {
                    state = 0;
                    used = "S";
                    rest = [-1, 0, 0, 0];
                }
                if (!(values[0] >= 0 && values[0] <= 4095) || !(values[3] >= 0 && values[3] <= 255) ||
                    !(state >= 0 && state <= 3)) throw new Skip("range");
            } catch (skip) {
                if (!(skip instanceof Skip)) throw skip;
                var key = skip.key;
                if (key === "number" && number === lastLine && fieldsRow.length === width) key = "cut";
                countRepair(repairs, key, number);
                continue;
            }
            if (trailing) countRepair(repairs, "trailing", number);
            if (clean.trimmed) countRepair(repairs, "trimmed", number);
            if (t >= 2147483648) {
                t -= 4294967296;
                wrapped++;
            }
            var eventText = kind === "full" ? fieldsRow[index.events] : "";
            rows.push({ line: number, ms: t, values: values, state: state, used: used, rest: rest,
                events: eventText, appended: appended });
            appended = false;
        }

        // Time: repeats, rows out of place, restarts and gaps.
        var kept = [];
        var seen = new Map();
        var order = [], orderHead = 0;
        var previous = null;
        var count = rows.length;
        for (var r = 0; r < count; r++) {
            var row = rows[r];
            if (row.appended) {
                seen.clear();
                order = [];
                orderHead = 0;
            }
            var dupKey = row.ms + "," + row.values.join(",") + "," + row.state + "," + row.used + "," +
                row.rest.join(",") + "," + row.events;
            if (seen.has(dupKey)) {
                countRepair(repairs, "duplicate", row.line);
                continue;
            }
            seen.set(dupKey, true);
            order.push(dupKey);
            if (order.length - orderHead > DUP_WINDOW) seen.delete(order[orderHead++]);
            var why = null, step = 0;
            if (row.appended && previous !== null && !(row.ms - previous.ms >= 0 && row.ms - previous.ms <= GAP_MS)) {
                // A header mid-file and the time starts again: another recording appended. (A
                // header with the time carrying on is only skipped.)
                why = "appended";
                step = row.ms - previous.ms;
            } else if (previous !== null) {
                step = row.ms - previous.ms;
                if (!(step >= 0 && step <= GAP_MS)) {
                    var after = r + 1 < count ? rows[r + 1] : null;
                    if (after !== null && after.ms - previous.ms >= 0 &&
                        after.ms - previous.ms <= GAP_MS && !(after.ms - row.ms >= 0 && after.ms - row.ms <= GAP_MS)) {
                        countRepair(repairs, "time", row.line);
                        seen.delete(dupKey);
                        order.pop();
                        continue;
                    }
                    why = step < 0 ? "restart" : "gap";
                }
            }
            kept.push([row, why, step]);
            previous = row;
        }

        var parts = [];
        kept.forEach(function (item) {
            if (item[1] || !parts.length) parts.push([item[1] || "start", item[2], [item[0]]]);
            else parts[parts.length - 1][2].push(item[0]);
        });
        var merged = [];
        parts.forEach(function (part) {
            var why = part[0], step = part[1], partRows = part[2];
            if (partRows.length < 2) {
                partRows.forEach(function (row) {
                    countRepair(repairs, "short", row.line);
                });
                return;
            }
            if (merged.length) {
                var before = merged[merged.length - 1][2];
                before = before[before.length - 1];
                step = partRows[0].ms - before.ms;
                if (why !== "appended") why = step < 0 ? "restart" : step > GAP_MS ? "gap" : null;
                if (why === null) {
                    Array.prototype.push.apply(merged[merged.length - 1][2], partRows);
                    return;
                }
            } else why = "start";
            merged.push([why, step, partRows]);
        });
        var total = 0;
        merged.forEach(function (part) {
            total += part[2].length;
        });
        if (total < 2) {
            throw new ReplayError(name + ": the recording has fewer than two rows that can be read" +
                (Object.keys(repairs).length ? " (" + skipsText(repairs) + ")" : ""));
        }

        var rec = new Recording();
        rec.name = name;
        rec.kind = kind;
        rec.readLines = lines.length;
        rec.settings = new RecordedSettings(info);
        rec.count = total;
        rec.ms = new Float64Array(total);
        rec.pressure = new Uint16Array(total);
        rec.avg = new Int32Array(total);
        rec.arousal = new Int32Array(total);
        rec.motor = new Uint8Array(total);
        rec.threshold = new Int32Array(total);
        rec.state = new Uint8Array(total);
        rec.modeUsed = new Uint8Array(total);
        rec.baseline = new Int32Array(total);
        rec.sustained = new Int32Array(total);
        rec.peaks = new Int32Array(total);
        rec.interval = new Int32Array(total);
        var events = new Array(total);
        rec.events = events;
        rec.segments = [];
        var offset = 0, shownEnd = null, n = 0;
        merged.forEach(function (part) {
            var partRows = part[2];
            var firstMs = partRows[0].ms;
            if (shownEnd !== null && firstMs + offset <= shownEnd) offset = shownEnd + RESTART_BAND_MS - firstMs;
            else if (shownEnd === null) offset = 0;
            var start = n;
            partRows.forEach(function (row) {
                var names = NONE;
                rec.settings.read(n, row.events);
                if (row.events) {
                    var found = eventNames(row.events, info.markers, unknown);
                    names = found.names.length ? found.names : NONE;
                    if (found.version !== null && rec.recordedVersion === null) rec.recordedVersion = found.version;
                }
                rec.ms[n] = row.ms + offset;
                rec.pressure[n] = row.values[0];
                rec.avg[n] = row.values[1];
                rec.arousal[n] = row.values[2];
                rec.motor[n] = row.values[3];
                rec.threshold[n] = row.values[4];
                rec.state[n] = row.state;
                rec.modeUsed[n] = row.used.charCodeAt(0);
                rec.baseline[n] = row.rest[0];
                rec.sustained[n] = row.rest[1];
                rec.peaks[n] = row.rest[2];
                rec.interval[n] = row.rest[3];
                events[n] = names;
                n++;
            });
            rec.segments.push(new Segment(start, n, part[0], part[1], offset, partRows[0].line));
            shownEnd = rec.ms[n - 1];
        });

        // The mode at the start of every segment.
        rec.notes = rec.notes.concat(notes);
        rec.segments.forEach(function (seg, k) {
            var i = seg.first;
            if (kind !== "full") {
                events[i] = ["mode_" + assumeMode];
                return;
            }
            if (events[i].some(function (event) {
                return MODES.indexOf(event) >= 0;
            })) return;
            if (k === 0) {
                if (!assumeMode) {
                    var missingMode = new ReplayError(
                        name + ": the first row does not name the mode (mode_manual or mode_auto in the " +
                        "events column). Is the start of the file missing? If you know the mode at the " +
                        "start, choose it under \"Mode at the start\"."
                    );
                    missingMode.needsMode = true;
                    throw missingMode;
                }
                events[i] = events[i].concat(["mode_" + assumeMode]);
                rec.notes.push("The first row names no mode: taken as " + assumeMode + ".");
                return;
            }
            var current = null;
            for (var j = i - 1; j >= 0 && current === null; j--) {
                var found = events[j].filter(function (event) {
                    return MODES.indexOf(event) >= 0;
                });
                if (found.length) current = found[found.length - 1];
            }
            current = current || "mode_manual";
            events[i] = events[i].concat([current]);
            rec.notes.push(
                "The part from line " + seg.line + " (after: " + seg.label() + ") names no mode at its first row: " +
                "taken as " + current.slice(5) + ", the mode in force before it."
            );
        });
        if (wrapped) {
            rec.notes.push(
                wrapped + " row(s) at the start had a time just below 2^32 (an older test build): read as a time " +
                "before 0."
            );
        }
        var unknownNames = Object.keys(unknown).sort();
        if (unknownNames.length) {
            rec.notes.push(
                "Events this firmware version does not know were left out: " + unknownNames.join(", ") +
                ". The recording may come from a newer firmware."
            );
        }
        var firsts = {};
        rec.segments.forEach(function (seg) {
            firsts[seg.first] = true;
        });
        var gaps = 0, longest = 0;
        for (var i = 1; i < total; i++) {
            var gap = rec.ms[i] - rec.ms[i - 1];
            if (!firsts[i] && gap > 100) {
                gaps++;
                if (gap > longest) longest = gap;
            }
        }
        if (gaps) {
            rec.notes.push(
                gaps + " gap(s) of more than 100 ms between rows, the longest " + longest + " ms (the device was busy, " +
                "for instance saving to the card). The control code counts such a step as 100 ms; " +
                "the replay does the same."
            );
        }
        rec.repairs = repairs;
        rec.text = rowsText(rec, info, 0, total, 0);
        rec.segments.forEach(function (seg) {
            seg.text = rec.segments.length === 1 ? rec.text : rowsText(rec, info, seg.first, seg.end, seg.offset);
        });
        return rec;
    }

    /** The rows first..end-1 as the host program reads them, with `offset` taken off the times. */
    function rowsText(rec, info, first, end, offset) {
        var out = [info.header];
        var changed = rec.settings.names();
        for (var i = first; i < end; i++) {
            out.push(
                (rec.ms[i] - offset) + "," + rec.pressure[i] + "," + rec.avg[i] + "," + rec.arousal[i] + "," +
                rec.motor[i] + "," + rec.threshold[i] + "," + rec.state[i] + "," +
                String.fromCharCode(rec.modeUsed[i]) + "," + rec.baseline[i] + "," + rec.sustained[i] + "," +
                rec.peaks[i] + "," + rec.interval[i] + "," + (changed[i] ? rec.events[i].concat(changed[i]) : rec.events[i]).join("|")
            );
        }
        return new TextEncoder().encode(out.join("\n") + "\n");
    }

    /** {head, lines: [[kind, count, text, [line numbers], more]], segments: [...]} or null without repairs. */
    function repairSummary(rec) {
        var repairs = rec.repairs, segments = rec.segments;
        if (!Object.keys(repairs).length && segments.length <= 1) return null;
        var skipped = 0, repaired = 0, restarts = 0, gaps = 0;
        SKIPS.forEach(function (item) {
            if (item[0] in repairs) skipped += repairs[item[0]][0];
        });
        REPAIRS.forEach(function (item) {
            if (item[0] in repairs) repaired += repairs[item[0]][0];
        });
        segments.forEach(function (seg) {
            if (seg.why === "restart" || seg.why === "appended") restarts++;
            if (seg.why === "gap") gaps++;
        });
        var head = "Read with repairs: " + rec.count + " rows read, " + skipped + " line(s) skipped";
        if (repaired) head += ", " + repaired + " row(s) repaired";
        if (restarts) head += ", " + restarts + " restart(s)";
        if (gaps) head += ", " + gaps + " gap(s)";
        var out = [head];
        SKIPS.concat(REPAIRS).forEach(function (item) {
            var key = item[0];
            if (!(key in repairs)) return;
            var entry = repairs[key];
            out.push("  " + (SKIP_KEYS.indexOf(key) >= 0 ? "skipped" : "repaired") + " " + entry[0] + ": " + item[1] +
                " (line" + (entry[0] > 1 ? "s" : "") + " " + entry[1].join(", ") + (entry[0] > entry[1].length ? ", ..." : "") + ")");
        });
        if (segments.length > 1) {
            out.push("  " + segments.length + " parts, each replayed from a fresh start:");
            segments.forEach(function (seg) {
                out.push("    " + clock(rec.ms[seg.first]) + "-" + clock(rec.ms[seg.end - 1]) + ", " + (seg.end - seg.first) +
                    " rows" + (seg.why === "start" ? "" : " (from line " + seg.line + ", after: " + seg.label() + ")"));
            });
            if (segments.some(function (seg) {
                return seg.offset;
            })) {
                out.push("  Times after a restart are drawn " + (RESTART_BAND_MS / 1000) + " s after the part before it, " +
                    "not as the device's clock read them.");
            }
        }
        return {
            lines: out, skipped: skipped, repaired: repaired, restarts: restarts, gaps: gaps,
        };
    }

    /** What a replay of a file with breaks (restarts, long gaps) cannot know. */
    function nearBreaks(rec) {
        var out = [];
        if (rec.segments.length > 1) {
            out.push(
                "Less reliable near a break: the replay starts afresh after each restart or gap (" +
                rec.segments.slice(1).map(function (seg) {
                    return seg.label() + " at " + clock(rec.ms[seg.first]);
                }).join(", ") + "), without what the device did before it, so the rows after one may differ from " +
                "what the device did: arousal for some seconds, the motor's ramp and the detector's baseline for " +
                "a minute or more."
            );
        }
        var skipped = 0;
        SKIP_KEYS.forEach(function (key) {
            if (key in rec.repairs) skipped += rec.repairs[key][0];
        });
        if (skipped) {
            out.push("Rows next to skipped lines are less reliable too: the control code sees a longer step there, " +
                "as after a stall.");
        }
        return out;
    }

    // ---- settings ----

    function Settings(info) {
        this.info = info;
        this.values = {}; // key -> text, as given to the host program; missing = firmware default
        this.notes = [];
        this.source = "the firmware's defaults";
        // Keys set on the page: they stay as set, whatever the recording changed them to while it ran.
        this.varied = {};
    }

    /** The value in force, as a number (on/off settings 0 or 1). */
    Settings.prototype.get = function (key) {
        if (Object.prototype.hasOwnProperty.call(this.values, key)) {
            var text = this.values[key];
            return text === "true" ? 1 : text === "false" ? 0 : parseInt(text, 10);
        }
        return this.info.settings[key].def;
    };

    Settings.prototype.copy = function () {
        var other = new Settings(this.info);
        Object.assign(other.values, this.values);
        other.notes = this.notes.slice();
        other.source = this.source;
        Object.assign(other.varied, this.varied);
        return other;
    };

    /** [[first row, value]]: the value in force, with the recording's own changes. */
    Settings.prototype.overTime = function (key, rec) {
        var out = [[0, this.get(key)]];
        if (this.varied[key]) return out;
        var probe = new Settings(this.info);
        rec.settings.changes.forEach(function (change) {
            if (change[1] !== key) return;
            probe.values[key] = change[2];
            out.push([change[0], probe.get(key)]);
        });
        return out;
    };

    /** The value at `row` of a list as overTime() gives it. */
    function valueAt(stretches, row) {
        var k = stretches.length - 1;
        while (k > 0 && stretches[k][0] > row) k--;
        return stretches[k][1];
    }

    /** Set from text, as typed. Gives the setting's name as the firmware spells it. */
    Settings.prototype.set = function (key, value) {
        var info = this.info;
        var wanted = String(key).toLowerCase();
        var match = info.keys.filter(function (name) {
            return name.toLowerCase() === wanted;
        });
        if (!match.length) {
            var near = info.controlKeys.filter(function (name) {
                return name.toLowerCase().indexOf(wanted) >= 0;
            });
            throw new ReplayError(
                "unknown setting \"" + key + "\"" +
                (near.length ? " (did you mean " + near.slice(0, 4).join(", ") + "?)" : "") + "."
            );
        }
        key = match[0];
        var spec = info.settings[key];
        var text = String(value).trim();
        if (spec.kind === "string") {
            throw new ReplayError("setting " + key + " is text and plays no part in a replay");
        }
        if (spec.kind === "bool") {
            var lowered = text.toLowerCase();
            if (["true", "on", "yes", "1"].indexOf(lowered) >= 0) text = "true";
            else if (["false", "off", "no", "0"].indexOf(lowered) >= 0) text = "false";
            else throw new ReplayError("setting " + key + ": \"" + value + "\" is not on or off");
        } else {
            var names = info.enums[key] || {};
            if (Object.prototype.hasOwnProperty.call(names, text.toLowerCase())) {
                text = String(names[text.toLowerCase()]);
            }
            var number;
            if (/^[+-]?(0|[1-9]\d*|0+)$/.test(text)) number = parseInt(text, 10);
            else if (/^[+-]?0[xX][0-9a-fA-F]+$/.test(text)) number = Number(text.replace(/^[+-]/, "")) * (text[0] === "-" ? -1 : 1);
            else {
                var choices = Object.keys(names);
                throw new ReplayError(
                    "setting " + key + ": \"" + value + "\" is not a whole number" +
                    (choices.length ? " (or one of: " + choices.join(", ") + ")" : "")
                );
            }
            if (!(number >= spec.low && number <= spec.high)) {
                throw new ReplayError(
                    "setting " + key + ": " + number + " does not fit (" + spec.low + " to " + spec.high + ")"
                );
            }
            text = String(number);
        }
        this.values[key] = text;
        this.varied[key] = true;
        return key;
    };

    /** The settings a recording was made with: its own, and this firmware's defaults for what it lacks. */
    function recordingSettings(rec, info) {
        var recorded = rec.settings;
        var settings = new Settings(info);
        if (!Object.keys(recorded.start).length) {
            settings.notes.push(
                "This recording was made before 2.1.3: it does not hold its settings. This firmware's defaults " +
                "are used; set the ones your device had under \"Try other settings\"."
            );
            return settings;
        }
        Object.assign(settings.values, recorded.start);
        settings.source = "in the recording";
        if (!recorded.whole()) {
            settings.notes.push(
                "This recording holds only " + recorded.listed + (recorded.expected ? " of the " + recorded.expected : "") +
                " of its settings (it is very short, or damaged). This firmware's defaults are used for the rest."
            );
        } else {
            var missing = info.controlKeys.filter(function (key) {
                return !(key in recorded.start);
            });
            if (missing.length) {
                settings.notes.push(
                    "The recording has no value for " + missing.length + " setting(s) this firmware's control code " +
                    "reads; the defaults are used: " + missing.map(function (key) {
                        return key + "=" + info.settings[key].def;
                    }).join(", ") + "."
                );
            }
        }
        var unknown = Object.keys(recorded.unknown).sort();
        if (unknown.length) {
            settings.notes.push(
                "The recording has " + unknown.length + " setting(s) this firmware version does not know: " +
                unknown.join(", ") + ". They were left out."
            );
        }
        return settings;
    }

    // ---- a run of the host program ----

    /**
     * Lines "SECONDS:setting=value" (settings changed during the recording) as host options.
     * Every value is checked now, with the name and the line it is on.
     */
    function changeOptions(text, settings) {
        var options = [];
        String(text || "").split("\n").forEach(function (line, k) {
            var item = line.trim();
            if (!item || item[0] === "#") return;
            var match = /^([0-9.]+)\s*:\s*(\w+)\s*=\s*(.+)$/.exec(item);
            if (!match || isNaN(parseFloat(match[1]))) {
                throw new ReplayError("line " + (k + 1) + " (\"" + item + "\"): expected SECONDS:setting=value");
            }
            var probe = settings.copy();
            var key;
            try {
                key = probe.set(match[2], match[3]);
            } catch (problem) {
                if (problem instanceof ReplayError) throw new ReplayError("line " + (k + 1) + ": " + problem.message);
                throw problem;
            }
            options.push("--at=" + round(parseFloat(match[1]) * 1000) + ":" + key + "=" + probe.values[key]);
        });
        return options;
    }

    /** The host program's command line for a replay of the recording on standard input. */
    function hostArgs(settings, options) {
        var args = ["replay", "--card=-"].concat(options || []);
        Object.keys(settings.varied).sort().forEach(function (key) {
            args.push("--keep=" + key);
        });
        Object.keys(settings.values).forEach(function (key) {
            args.push(key + "=" + settings.values[key]);
        });
        return args;
    }

    function Result(count) {
        this.count = count;
        this.avg = new Int32Array(count);
        this.arousal = new Int32Array(count);
        this.motor = new Int32Array(count);
        this.threshold = new Int32Array(count);
        this.state = new Uint8Array(count);
        this.modeUsed = new Uint8Array(count);
        this.baseline = new Int32Array(count);
        this.sustained = new Int32Array(count);
        this.peaks = new Int32Array(count);
        this.interval = new Int32Array(count);
        this.events = new Array(count);
        this.ctl = new Int8Array(count); // -1 not in automatic mode, 0 running, 1 cooldown, 2 resuming
        this.trough = new Int32Array(count);
        this.sync = null; // first row from which the detector's whole state is known
        this.jitter = []; // [row, low, high]: the random part each followed cooldown must have had
    }

    Result.prototype.eventRows = function (names) {
        return eventRows(this.events, names);
    };

    /** out: what the host program wrote (Uint8Array). count: the rows of the recording. */
    function parseResult(out, count) {
        var res = new Result(count);
        var decoder = new TextDecoder();
        var size = out.length;
        var at = 0;
        var row = 0;
        var number = function () {
            // A whole number up to the next comma or line end; leaves `at` after the comma.
            var negative = false, value = 0, c;
            if (out[at] === 45) {
                negative = true;
                at++;
            }
            while (at < size && (c = out[at]) >= 48 && c <= 57) {
                value = value * 10 + (c - 48);
                at++;
            }
            if (out[at] === 44) at++;
            return negative ? -value : value;
        };
        while (at < size) {
            var end = out.indexOf(10, at);
            if (end < 0) end = size;
            var first = out[at];
            if (first === 35) { // "#..."
                var parts = decoder.decode(out.subarray(at, end)).split(/\s+/);
                if (parts[0] === "#sync" && res.sync === null) res.sync = parseInt(parts[1], 10);
                else if (parts[0] === "#jitter") {
                    res.jitter.push([parseInt(parts[1], 10), parseInt(parts[3], 10), parseInt(parts[4], 10)]);
                }
            } else if (first !== 109 && end > at) { // not the header ("millis...")
                if (row >= count) throw new Error("the replay returned more rows than the recording has");
                number();
                number();
                res.avg[row] = number();
                res.arousal[row] = number();
                res.motor[row] = number();
                res.threshold[row] = number();
                res.state[row] = number();
                res.modeUsed[row] = out[at];
                at += 2;
                res.baseline[row] = number();
                res.sustained[row] = number();
                res.peaks[row] = number();
                res.interval[row] = number();
                var comma = out.indexOf(44, at);
                res.events[row] = comma > at ? decoder.decode(out.subarray(at, comma)).split("|") : NONE;
                at = comma + 1;
                res.ctl[row] = number();
                res.trough[row] = number();
                row++;
            }
            at = end + 1;
        }
        if (row !== count) throw new Error("the replay returned " + row + " rows for " + count);
        return res;
    }

    /**
     * Replay a recording: runOne(args, input) runs the host program and gives what it wrote (it
     * throws if the program failed). A recording read in segments is replayed one segment at a
     * time, each from a fresh start, and the results are put together, as replay.py's run_host.
     */
    function replayRecording(rec, settings, options, runOne) {
        var segments = rec.segments;
        var res;
        if (segments.length <= 1) {
            res = parseResult(runOne(hostArgs(settings, options), rec.text), rec.count);
            res.syncs = [res.sync];
            return res;
        }
        res = new Result(rec.count);
        res.syncs = [];
        segments.forEach(function (seg) {
            var shifted = (options || []).map(function (option) {
                var match = /^--at=(-?\d+):(.*)$/.exec(option);
                // --at is in the times shown (those of the whole file); the host reads the segment's own.
                return match ? "--at=" + (parseInt(match[1], 10) - seg.offset) + ":" + match[2] : option;
            });
            // What the recording had changed by then is still in force.
            var now = settings.copy();
            rec.settings.changes.forEach(function (change) {
                if (change[0] < seg.first && !settings.varied[change[1]]) now.values[change[1]] = change[2];
            });
            var part = parseResult(runOne(hostArgs(now, shifted), seg.text), seg.end - seg.first);
            ["avg", "arousal", "motor", "threshold", "state", "modeUsed", "baseline", "sustained", "peaks",
                "interval", "ctl", "trough"].forEach(function (name) {
                res[name].set(part[name], seg.first);
            });
            for (var i = 0; i < part.count; i++) res.events[seg.first + i] = part.events[i];
            var sync = part.sync !== null ? part.sync + seg.first : null;
            res.syncs.push(sync);
            if (res.sync === null && sync !== null && seg.first === 0) res.sync = sync;
            part.jitter.forEach(function (item) {
                res.jitter.push([item[0] + seg.first, item[1], item[2]]);
            });
        });
        return res;
    }

    /**
     * The value the device would use for a setting that is off at 0 and otherwise has a lowest value
     * (src/config_defs.c, _validate_ranges). The replay itself takes what it is given.
     */
    function deviceValue(key, settings) {
        var value = settings.get(key);
        var least = 0;
        if (key === "arousal_drift_follow_s") least = 5;
        if (key === "od_auto_rezero_ms") {
            least = 30000;
            if (settings.get("od_auto_rezero_before_orgasm")) least = Math.max(least, settings.get("od_sustained_fallback_ms") + 1000);
        }
        return value > 0 && value < least ? least : value;
    }

    // ---- comparing a replay with its recording ----

    /** Consecutive row numbers as [first, last] pairs. */
    function runsOf(rows) {
        var out = [];
        rows.forEach(function (i) {
            if (out.length && i === out[out.length - 1][1] + 1) out[out.length - 1][1] = i;
            else out.push([i, i]);
        });
        return out;
    }

    /** Pairs events of the same name at most SHIFT_ROWS apart. */
    function matchEvents(recorded, replayed) {
        var same = [], shifted = [], extra = [];
        var left = recorded.slice();
        replayed.forEach(function (item) {
            var row = item[0], name = item[1], k;
            for (k = 0; k < left.length; k++) {
                if (left[k][0] === row && left[k][1] === name) {
                    left.splice(k, 1);
                    same.push(item);
                    return;
                }
            }
            for (k = 0; k < left.length; k++) {
                if (left[k][1] === name && Math.abs(left[k][0] - row) <= SHIFT_ROWS) {
                    shifted.push([left[k][0], row, name]);
                    left.splice(k, 1);
                    return;
                }
            }
            extra.push(item);
        });
        return { same: same, shifted: shifted, missing: left, extra: extra };
    }

    /** Row by row: does the replay give what the device recorded? */
    function compare(rec, res, settings) {
        var check = {
            ok: true, lines: [], hints: [], start: 0, thresholdRows: 0, firstThresholdRow: -1,
            stateMismatchRows: 0, eventsRecorded: 0,
        };
        var add = function (good, text) {
            check.lines.push((good ? "ok  " : "FAIL") + "  " + text);
            if (!good) check.ok = false;
        };
        var count = rec.count;
        var modes = rec.modeAt();
        var hasDetect = rec.kind !== "readings only";
        var hasEvents = rec.kind === "full";
        var ms = rec.ms;
        var i;

        // A recording does not begin at power-on. What the device did before the first row is not
        // in the file, so the first rows can differ: until the recording shows the detector at
        // rest, and until arousal left over from before the first row has decayed. Those rows are
        // not checked; SETTLE_MAX_MS is the longest that arousal is given.
        // A file read in segments (restarts, long gaps) has such a beginning at every segment.
        var syncs = res.syncs || [res.sync];
        var checked = new Uint8Array(count); // rows the check compares
        var detected = new Uint8Array(count); // rows where the detector's state is known as well
        rec.segments.forEach(function (seg, k) {
            var segSync = syncs[k], first = seg.first, end = seg.end, j;
            var settle = first;
            for (j = first; j < end; j++) {
                if (ms[j] - ms[first] >= SETTLE_MAX_MS) break;
                if (Math.abs(rec.arousal[j] - res.arousal[j]) > AROUSAL_TOLERANCE) settle = j + 1;
            }
            var start = Math.max(settle, segSync !== null ? segSync : first);
            if (k === 0) check.start = start;
            for (j = start; j < end; j++) {
                checked[j] = 1;
                detected[j] = segSync !== null ? 1 : 0;
            }
            if (start > first) {
                var why = [];
                if (segSync !== null && segSync > first) {
                    why.push("the detector is away from rest until " + clock(ms[segSync] - ms[first]));
                }
                if (settle > first) {
                    var most = 0;
                    for (j = first; j < settle; j++) most = Math.max(most, Math.abs(rec.arousal[j] - res.arousal[j]));
                    why.push("arousal is out of step by up to " + most + " until " +
                        (settle < end ? clock(ms[settle] - ms[first]) : "the end"));
                }
                if (k === 0) {
                    check.lines.push(
                        "--    the first " + clock(ms[Math.min(start, count - 1)] - ms[0]) + " are not checked: the " +
                        "recording begins in the middle of things (" + why.join("; ") + "), and what the device " +
                        "did before the first row is not in the file"
                    );
                } else {
                    check.lines.push(
                        "--    after the break at " + clock(ms[first]) + " (" + seg.label() + "): the first " +
                        clock(ms[Math.min(start, end - 1)] - ms[first]) + " are not checked, the replay starts " +
                        "afresh there (" + why.join("; ") + ")"
                    );
                }
            } else if (k > 0) {
                check.lines.push("--    after the break at " + clock(ms[first]) + " (" + seg.label() +
                    "): the replay starts afresh there");
            }
        });
        var sync = null;
        for (i = 0; i < syncs.length && sync === null; i++) sync = syncs[i];
        var checkedRows = 0, detectedRows = 0;
        for (i = 0; i < count; i++) {
            checkedRows += checked[i];
            detectedRows += detected[i];
        }

        // The limit in force.
        var bad = 0, firstBad = -1;
        for (i = 0; i < count; i++) {
            if (rec.threshold[i] !== res.threshold[i]) {
                if (firstBad < 0) firstBad = i;
                bad++;
            }
        }
        check.thresholdRows = bad;
        check.firstThresholdRow = firstBad;
        if (bad) {
            add(false, "limit: " + bad + " rows differ, first at " + clock(ms[firstBad]) + " (recording " +
                rec.threshold[firstBad] + ", replay " + res.threshold[firstBad] + ")");
        } else add(true, "limit: the same in all " + count + " rows");

        // The detector.
        var worst;
        if (!hasDetect) check.lines.push("--    detector: not in this recording's columns");
        else if (sync === null) {
            add(false, "detector: the recording never shows the detector at rest, so its state " +
                "cannot be followed");
        } else {
            var rows = [];
            for (i = 0; i < count; i++) if (detected[i] && rec.state[i] !== res.state[i]) rows.push(i);
            var runs = runsOf(rows);
            var longRuns = runs.filter(function (run) {
                return run[1] - run[0] + 1 > SHIFT_ROWS;
            });
            check.stateMismatchRows = rows.length;
            var text = "detector state: " + rows.length + " of " + detectedRows + " rows differ";
            if (rows.length && !longRuns.length) {
                text += " (" + runs.length + " change(s) one or two rows early or late: rounding)";
            } else if (longRuns.length) {
                var first = longRuns[0][0];
                text += ", first at " + clock(ms[first]) + " for " + (longRuns[0][1] - first + 1) +
                    " rows (recording " + rec.state[first] + ", replay " + res.state[first] + ")";
            }
            add(!longRuns.length, text);
            worst = 0;
            for (i = 0; i < count; i++) if (detected[i]) worst = Math.max(worst, Math.abs(rec.baseline[i] - res.baseline[i]));
            add(worst <= BASELINE_TOLERANCE, "detector baseline: largest difference " + worst);
        }

        // Events.
        if (hasEvents) {
            var kept = function (item) {
                return (DETECTOR_EVENTS.indexOf(item[1]) >= 0 ? detected : checked)[item[0]] === 1;
            };
            var recorded = rec.eventRows(EVENTS).filter(kept);
            var replayed = res.eventRows(EVENTS).filter(kept);
            var matched = matchEvents(recorded, replayed);
            check.eventsRecorded = recorded.length;
            var named = function (item) {
                return item[1] + " " + clock(ms[item[0]]);
            };
            var line = "events: " + recorded.length + " recorded, " + matched.same.length + " replayed at the same row";
            if (matched.shifted.length) line += ", " + matched.shifted.length + " one or two rows off";
            if (matched.missing.length) line += "; not replayed: " + matched.missing.slice(0, 5).map(named).join(", ");
            if (matched.extra.length) line += "; only in the replay: " + matched.extra.slice(0, 5).map(named).join(", ");
            add(!matched.missing.length && !matched.extra.length, line);
        } else check.lines.push("--    events: not in this recording's columns");

        // Arousal and the motor.
        worst = 0;
        var differing = 0, d;
        for (i = 0; i < count; i++) {
            if (!checked[i]) continue;
            d = Math.abs(rec.arousal[i] - res.arousal[i]);
            if (d) differing++;
            if (d > worst) worst = d;
        }
        add(worst <= AROUSAL_TOLERANCE, "arousal: largest difference " + worst + " (" + differing + " of " +
            checkedRows + " rows differ; 1 or 2 is rounding)");
        var auto = 0, over = -1, overMost = 0;
        var top = settings.overTime("motor_max_speed", rec);
        worst = 0;
        differing = 0;
        for (i = 0; i < count; i++) {
            if (!checked[i] || modes[i] !== 1) continue;
            auto++;
            d = Math.abs(rec.motor[i] - res.motor[i]);
            if (d) differing++;
            if (d > worst) worst = d;
            if (rec.motor[i] > valueAt(top, i)) {
                if (over < 0) over = i;
                if (rec.motor[i] > overMost) overMost = rec.motor[i];
            }
        }
        if (auto) {
            add(worst <= MOTOR_TOLERANCE, "motor in automatic mode: largest difference " + worst + " (" +
                differing + " of " + auto + " rows differ)");
            if (over >= 0 && worst > MOTOR_TOLERANCE) {
                check.hints.push({
                    kind: "motor_max_speed", seconds: fixed1(ms[over] / 1000), value: overMost,
                    text: "The motor reached " + overMost + " in the recording, above motor_max_speed " +
                        valueAt(top, over) + " in the settings: the setting was changed during or after the recording.",
                });
            }
        }

        // The random part of each cooldown, worked out from where the motor restarted.
        if (res.jitter.length) {
            var spreads = settings.overTime("cooldown_random_ms", rec);
            var delays = settings.overTime("cooldown_delay_ms", rec);
            var most = function (row) {
                // The random part was drawn at the stop: the setting as it was then, or later.
                var stop = row;
                while (stop > 0 && rec.events[stop].indexOf("denial") < 0) stop--;
                return Math.max(valueAt(spreads, stop), valueAt(spreads, row));
            };
            var impossible = res.jitter.filter(function (item) {
                return item[2] < 0 || item[1] >= Math.max(spreads.length === 1 ? spreads[0][1] : most(item[0]), 1);
            });
            var cool = "cooldowns: " + res.jitter.length + " restart(s) taken from the recording";
            if (impossible.length) {
                var spread = valueAt(spreads, impossible[0][0]), delay = valueAt(delays, impossible[0][0]);
                cool += "; " + impossible.length + " of them not possible with cooldown_delay_ms " + delay +
                    " and cooldown_random_ms " + spread + " (the one ending at " + clock(ms[impossible[0][0]]) +
                    " lasted " + (impossible[0][2] + delay) + " ms)";
            } else cool += ", all within the cooldown settings";
            add(!impossible.length, cool);
        }
        return check;
    }

    /** [[first row, limit]] for each stretch of one recorded limit. */
    function limitStretches(rec) {
        var out = [];
        for (var i = 0; i < rec.count; i++) {
            if (!out.length || out[out.length - 1][1] !== rec.threshold[i]) out.push([i, rec.threshold[i]]);
        }
        return out;
    }

    /**
     * The whole check, as `replay.py check` does it. run(settings, options) gives a Result.
     * verdict: "pass", "pass-limit" (it passes once the limit is taken from the recording) or "fail".
     */
    function checkRecording(rec, settings, options, run) {
        var res = run(settings, options);
        var out = {
            verdict: "fail", check: compare(rec, res, settings), res: res,
            followed: null, followedRes: null, stretches: null, settingsLimit: res.threshold[0],
        };
        if (out.check.thresholdRows && options.indexOf("--follow-limit=1") < 0) {
            // The limit is not what the settings say: try again with the limit the recording shows.
            out.followedRes = run(settings, options.concat(["--follow-limit=1"]));
            out.followed = compare(rec, out.followedRes, settings);
            out.stretches = limitStretches(rec);
        }
        if (out.check.ok) out.verdict = "pass";
        else if (out.followed && out.followed.ok) out.verdict = "pass-limit";
        return out;
    }

    // ---- what one replay did, set against its recording ----

    function Outcome(rec, res) {
        this.rec = rec;
        this.res = res;
        // Detector events count only where the detector's state is known: from each segment's
        // "#sync" row on.
        var syncs = res.syncs || [res.sync];
        var known = new Uint8Array(rec.count);
        rec.segments.forEach(function (seg, k) {
            if (syncs[k] === null) return;
            for (var j = syncs[k]; j < seg.end; j++) known[j] = 1;
        });
        var rowsOf = function (source, name, onlyKnown) {
            return source.eventRows([name]).filter(function (item) {
                return !onlyKnown || known[item[0]] === 1;
            });
        };
        var justRows = function (items) {
            return items.map(function (item) {
                return item[0];
            });
        };
        this.stops = justRows(rowsOf(res, "denial", false));
        this.permits = justRows(rowsOf(res, "permit", false));
        this.reports = justRows(rowsOf(res, "orgasm", true));
        this.edges = justRows(rowsOf(res, "edge", true));
        this.recordedStops = rowsOf(rec, "denial", false);
        this.recordedReports = rowsOf(rec, "orgasm", true);
        this.marks = rec.marks();
        this.autoMs = 0;
        this.motorMs = 0;
        // The step into a segment is a break, not time the device ran.
        var firsts = new Uint8Array(rec.count);
        rec.segments.forEach(function (seg) {
            firsts[seg.first] = 1;
        });
        for (var i = 1; i < rec.count; i++) {
            if (res.ctl[i] < 0 || firsts[i]) continue;
            this.autoMs += rec.ms[i] - rec.ms[i - 1];
            if (res.motor[i] > 0) this.motorMs += rec.ms[i] - rec.ms[i - 1];
        }
    }

    /** The item of [[row, name]] nearest in time to `row`: [name, seconds from row to it, its row]. */
    function nearest(row, items, rec) {
        var best = null;
        items.forEach(function (item) {
            if (best === null || Math.abs(rec.ms[item[0]] - rec.ms[row]) < Math.abs(rec.ms[best[0]] - rec.ms[row])) {
                best = item;
            }
        });
        return best && [best[1], (rec.ms[best[0]] - rec.ms[row]) / 1000, best[0]];
    }

    function relative(found, rec) {
        if (!found) return "-";
        var seconds = found[1];
        if (Math.abs(seconds) < 0.05) return "at " + found[0] + " (" + clock(rec.ms[found[2]]) + ")";
        return fixed1(Math.abs(seconds)) + " s " + (seconds > 0 ? "before" : "after") + " " + found[0] +
            " (" + clock(rec.ms[found[2]]) + ")";
    }

    /** One row per stop: number, time, arousal / limit, motor before, nearest mark, stop, orgasm. */
    Outcome.prototype.stopTable = function () {
        var rec = this.rec, res = this.res, self = this;
        return this.stops.map(function (i, k) {
            return [
                String(k + 1), clock(rec.ms[i]), res.arousal[i] + " / " + res.threshold[i],
                String(i > 0 ? res.motor[i - 1] : 0),
                relative(nearest(i, self.marks, rec), rec),
                relative(nearest(i, self.recordedStops, rec), rec),
                relative(nearest(i, self.recordedReports, rec), rec),
            ];
        });
    };

    /** Percent of automatic mode with the motor on, or null without automatic mode. */
    Outcome.prototype.motorPercent = function () {
        return this.autoMs ? round(100 * this.motorMs / this.autoMs) : null;
    };

    var OPEN_LOOP =
        "Open loop: the pressure is the recorded one. From the first stop that differs from the " +
        "recording on, the body would have answered differently, so later rows show what the device " +
        "would have done with this pressure, not what would have happened.";
    var NOT_ADVICE =
        "One recording of one person on one day says what these settings do with that pressure. It " +
        "is not advice on what the settings should be.";

    return {
        ReplayError: ReplayError, EVENTS: EVENTS, MODES: MODES, SHIFT_ROWS: SHIFT_ROWS,
        OPEN_LOOP: OPEN_LOOP, NOT_ADVICE: NOT_ADVICE,
        fixed1: fixed1, round: round, clock: clock,
        parseInfo: parseInfo, loadRecording: loadRecording, repairSummary: repairSummary, nearBreaks: nearBreaks, versionNote: versionNote,
        replayRecording: replayRecording, MAX_FILE_BYTES: MAX_FILE_BYTES,
        Settings: Settings, recordingSettings: recordingSettings, deviceValue: deviceValue,
        changeOptions: changeOptions, hostArgs: hostArgs, parseResult: parseResult,
        compare: compare, limitStretches: limitStretches, checkRecording: checkRecording,
        Outcome: Outcome, nearest: nearest, relative: relative,
    };
})();

if (typeof module !== "undefined" && module.exports) module.exports = ReplayLib;
