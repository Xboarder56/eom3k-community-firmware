/*
 * lib.js: what replay.py does around the control code, for the page: reading a recording and a
 * config.json, the options of a run, reading the replayed rows, and the check that compares a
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
     * a file that does not say which mode it was in.
     */
    function loadRecording(data, name, info, assumeMode) {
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
            if (width === 13 && fields[12].trim()) {
                names = [];
                fields[12].trim().split("|").forEach(function (event) {
                    if (info.markers.indexOf(event) >= 0) names.push(event);
                    else unknown[event] = true;
                });
                if (!names.length) names = NONE;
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
        var out = [info.header];
        for (i = 0; i < count; i++) {
            out.push(
                rec.ms[i] + "," + rec.pressure[i] + "," + rec.avg[i] + "," + rec.arousal[i] + "," +
                rec.motor[i] + "," + rec.threshold[i] + "," + rec.state[i] + "," +
                String.fromCharCode(rec.modeUsed[i]) + "," + rec.baseline[i] + "," + rec.sustained[i] + "," +
                rec.peaks[i] + "," + rec.interval[i] + "," + events[i].join("|")
            );
        }
        rec.text = new TextEncoder().encode(out.join("\n") + "\n");
        return rec;
    }

    // ---- settings ----

    function Settings(info) {
        this.info = info;
        this.values = {}; // key -> text, as given to the host program; missing = firmware default
        this.notes = [];
        this.source = "the firmware's defaults";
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
        return other;
    };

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
        return key;
    };

    /** text: the contents of config.json, or null for the firmware's defaults. */
    function loadSettings(text, name, info) {
        var settings = new Settings(info);
        if (text === null || text === undefined) {
            settings.notes.push(
                "No config.json: the firmware's default settings are used. A check only passes if " +
                "the recording was made with them."
            );
            return settings;
        }
        var data;
        try {
            data = JSON.parse(text.charCodeAt(0) === 0xfeff ? text.slice(1) : text);
        } catch (problem) {
            throw new ReplayError(
                name + " is not a JSON file (" + problem.message + "). Give the config.json from the SD card."
            );
        }
        var isObject = function (value) {
            return value !== null && typeof value === "object" && !Array.isArray(value);
        };
        var has = function (object, key) {
            return Object.prototype.hasOwnProperty.call(object, key);
        };
        if (isObject(data) && !has(data, "sensitivity_threshold")) {
            // A saved WebSocket reply: {"configList": {...}}.
            var inner = Object.keys(data).map(function (key) {
                return data[key];
            }).filter(function (value) {
                return isObject(value) && has(value, "sensitivity_threshold");
            });
            if (inner.length === 1) data = inner[0];
        }
        if (!isObject(data) || !Object.keys(data).some(function (key) {
            return has(info.settings, key);
        })) {
            throw new ReplayError(
                name + " does not look like the device's config.json (no setting of this firmware in it)."
            );
        }
        settings.source = name;
        var unknown = [];
        Object.keys(data).forEach(function (key) {
            if (key[0] === "$" || key[0] === "_") return;
            if (!has(info.settings, key)) {
                unknown.push(key);
                return;
            }
            var kind = info.settings[key].kind;
            if (kind === "string") return;
            var value = data[key];
            var asText;
            if (typeof value === "boolean") asText = value ? "true" : "false";
            else if (typeof value === "number" && Number.isInteger(value)) asText = String(value);
            else {
                throw new ReplayError(
                    name + ": setting " + key + " is " + JSON.stringify(value) + ", expected " +
                    (kind === "bool" ? "true or false" : "a whole number")
                );
            }
            try {
                settings.set(key, asText);
            } catch (problem) {
                if (problem instanceof ReplayError) throw new ReplayError(name + ": " + problem.message);
                throw problem;
            }
        });
        var missing = info.controlKeys.filter(function (key) {
            return !has(data, key);
        });
        if (missing.length) {
            settings.notes.push(
                "config.json has no value for " + missing.length + " setting(s) the control code reads; the firmware's " +
                "defaults are used, as the device does: " + missing.map(function (key) {
                    return key + "=" + info.settings[key].def;
                }).join(", ") + ". If the file is from an older firmware this is expected (new settings default to off)."
            );
        }
        if (unknown.length) {
            settings.notes.push(
                "config.json has " + unknown.length + " setting(s) this firmware version does not know: " +
                unknown.sort().join(", ") + ". If they are control settings of a newer firmware, use the page " +
                "built from that version."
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
        var sync = res.sync;
        var settle = 0;
        for (i = 0; i < count; i++) {
            if (ms[i] - ms[0] >= SETTLE_MAX_MS) break;
            if (Math.abs(rec.arousal[i] - res.arousal[i]) > AROUSAL_TOLERANCE) settle = i + 1;
        }
        var start = Math.max(settle, sync || 0);
        check.start = start;
        if (start > 0) {
            var why = [];
            if (sync) why.push("the detector is away from rest until " + clock(ms[sync] - ms[0]));
            if (settle) {
                var most = 0;
                for (i = 0; i < settle; i++) most = Math.max(most, Math.abs(rec.arousal[i] - res.arousal[i]));
                why.push("arousal is out of step by up to " + most + " until " +
                    (settle < count ? clock(ms[settle] - ms[0]) : "the end"));
            }
            check.lines.push(
                "--    the first " + clock(ms[Math.min(start, count - 1)] - ms[0]) + " are not checked: the " +
                "recording begins in the middle of things (" + why.join("; ") + "), and what the device " +
                "did before the first row is not in the file"
            );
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
            for (i = start; i < count; i++) if (rec.state[i] !== res.state[i]) rows.push(i);
            var runs = runsOf(rows);
            var longRuns = runs.filter(function (run) {
                return run[1] - run[0] + 1 > SHIFT_ROWS;
            });
            check.stateMismatchRows = rows.length;
            var text = "detector state: " + rows.length + " of " + (count - start) + " rows differ";
            if (rows.length && !longRuns.length) {
                text += " (" + runs.length + " change(s) one or two rows early or late: rounding)";
            } else if (longRuns.length) {
                var first = longRuns[0][0];
                text += ", first at " + clock(ms[first]) + " for " + (longRuns[0][1] - first + 1) +
                    " rows (recording " + rec.state[first] + ", replay " + res.state[first] + ")";
            }
            add(!longRuns.length, text);
            worst = 0;
            for (i = start; i < count; i++) worst = Math.max(worst, Math.abs(rec.baseline[i] - res.baseline[i]));
            add(worst <= BASELINE_TOLERANCE, "detector baseline: largest difference " + worst);
        }

        // Events.
        if (hasEvents) {
            var from = sync !== null ? start : count;
            var kept = function (item) {
                return item[0] >= (DETECTOR_EVENTS.indexOf(item[1]) >= 0 ? from : start);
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
        for (i = start; i < count; i++) {
            d = Math.abs(rec.arousal[i] - res.arousal[i]);
            if (d) differing++;
            if (d > worst) worst = d;
        }
        add(worst <= AROUSAL_TOLERANCE, "arousal: largest difference " + worst + " (" + differing + " of " +
            (count - start) + " rows differ; 1 or 2 is rounding)");
        var auto = 0, over = -1, overMost = 0;
        var top = settings.get("motor_max_speed");
        worst = 0;
        differing = 0;
        for (i = start; i < count; i++) {
            if (modes[i] !== 1) continue;
            auto++;
            d = Math.abs(rec.motor[i] - res.motor[i]);
            if (d) differing++;
            if (d > worst) worst = d;
            if (rec.motor[i] > top) {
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
                    text: "The motor reached " + overMost + " in the recording, above motor_max_speed " + top +
                        " in config.json: the setting was changed during or after the recording.",
                });
            }
        }

        // The random part of each cooldown, worked out from where the motor restarted.
        if (res.jitter.length) {
            var spread = settings.get("cooldown_random_ms");
            var delay = settings.get("cooldown_delay_ms");
            var impossible = res.jitter.filter(function (item) {
                return item[2] < 0 || item[1] >= Math.max(spread, 1);
            });
            var cool = "cooldowns: " + res.jitter.length + " restart(s) taken from the recording";
            if (impossible.length) {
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
        var sync = res.sync !== null ? res.sync : rec.count;
        var rowsOf = function (source, name, from) {
            return source.eventRows([name]).filter(function (item) {
                return item[0] >= from;
            });
        };
        var justRows = function (items) {
            return items.map(function (item) {
                return item[0];
            });
        };
        this.stops = justRows(rowsOf(res, "denial", 0));
        this.permits = justRows(rowsOf(res, "permit", 0));
        this.reports = justRows(rowsOf(res, "orgasm", sync));
        this.edges = justRows(rowsOf(res, "edge", sync));
        this.recordedStops = rowsOf(rec, "denial", 0);
        this.recordedReports = rowsOf(rec, "orgasm", sync);
        this.marks = rec.marks();
        this.autoMs = 0;
        this.motorMs = 0;
        for (var i = 1; i < rec.count; i++) {
            if (res.ctl[i] < 0) continue;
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
        parseInfo: parseInfo, loadRecording: loadRecording,
        Settings: Settings, loadSettings: loadSettings,
        changeOptions: changeOptions, hostArgs: hostArgs, parseResult: parseResult,
        compare: compare, limitStretches: limitStretches, checkRecording: checkRecording,
        Outcome: Outcome, nearest: nearest, relative: relative,
    };
})();

if (typeof module !== "undefined" && module.exports) module.exports = ReplayLib;
