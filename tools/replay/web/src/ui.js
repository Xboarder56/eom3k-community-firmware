/*
 * ui.js: the page. Opens the two files with the File API, runs the check, and replays the
 * recording again on every change of a setting.
 *
 * Nothing here talks to a network, and nothing is kept: the page's Content-Security-Policy
 * (index.html) forbids connections, and this file uses none of the browser's stores or cookies
 * (tools/replay/test_web.py looks for their names in the built page).
 */
(function () {
    "use strict";

    var L = ReplayLib;
    var $ = function (id) {
        return document.getElementById(id);
    };
    var el = function (tag, attrs, kids) {
        var node = document.createElement(tag);
        Object.keys(attrs || {}).forEach(function (name) {
            if (name === "text") node.textContent = attrs[name];
            else if (name === "class") node.className = attrs[name];
            else node.setAttribute(name, attrs[name]);
        });
        (kids || []).forEach(function (kid) {
            node.appendChild(typeof kid === "string" ? document.createTextNode(kid) : kid);
        });
        return node;
    };

    // The settings shown with a slider or a switch, in groups. A key this firmware does not have
    // is left out; every other setting the control code reads lands in the last group, except
    // those in NOT_USED.
    //
    // `when(get)`: shown only while the settings it depends on make it matter (get: the value in
    // force of a setting). A setting changed here stays shown, so nothing in force is ever hidden.
    // The dependencies are the firmware's: orgasm_detection.c (od_mode branches, _relax_skip,
    // series mode, auto re-zero), orgasm_control.c (use_average_values, cal_enabled, the limit
    // floor that only bounds an offset, which the replay has only while following the limit).
    var MODE_RHYTHMIC = 1, MODE_SUSTAINED = 2, MODE_SERIES = 3;
    var GROUPS = [
        {
            title: "Arousal and the limit", open: true, items: [
                { key: "sensitivity_threshold", label: "Arousal Limit", min: 10, max: 1200, note: "Arousal at which the motor stops. Lower stops sooner." },
                { special: "follow" },
                { key: "arousal_limit_floor_percent", label: "Limit Floor", min: 0, max: 100, note: "Percent of the Arousal Limit the limit taken from the recording never goes below. 0: off.", when: function () { return state.follow; } },
                { key: "arousal_peak_min_amplitude", label: "Smallest squeeze counted", min: 0, max: 200, note: "The smallest squeeze that adds to arousal. 0: a tenth of the limit." },
                { key: "od_clench_arousal_boost", label: "Clench Boost", note: "Add to arousal while a clench is seen, so a clench brings the stop sooner." },
                { key: "od_clench_arousal_boost_amount", label: "Boost Amount", min: 0, max: 50, note: "How much is added each control step (about 35 a second).", when: function (get) { return get("od_clench_arousal_boost"); } },
                { key: "arousal_decay_rate", label: "Arousal Decay Rate", min: 0, max: 100, note: "How slowly arousal fades: the share kept per 1.42 s." },
                { key: "arousal_decay_mode", label: "Decay mode", choices: { 0: "0: as always", 1: "1: plain exponential" }, note: "Plain exponential fades faster from a high arousal and slower from a low one: it needs re-tuning." },
                { key: "arousal_early_stop", label: "Early Stop", note: "Stop as soon as the squeeze in progress would cross the limit, not at its peak." },
                { key: "arousal_drift_follow_s", label: "Drift follow", min: 0, max: 120, note: "Seconds over which a slow rise of the pressure is followed, not counted as a squeeze. 0: off." },
                { key: "arousal_holdoff_ms", label: "Arousal Hold-Off", min: 0, max: 5000, step: 50, note: "ms after the motor restarts during which arousal is not checked against the limit." },
                { key: "use_average_values", label: "Averaged pressure", note: "Arousal from the averaged pressure (smoother, slower)." },
                { key: "pressure_smoothing", label: "Pressure Smoothing", min: 1, max: 255, note: "Readings averaged.", when: function (get) { return get("use_average_values"); } },
            ],
        },
        {
            title: "Limit Scaling", items: [
                { key: "cal_enabled", label: "Limit Scaling", note: "Scale the limit by how today's clench compares with the reference clench." },
                { special: "scale", when: function (get) { return get("cal_enabled"); } },
                { key: "cal_clench", label: "Clench of the last calibration", min: 0, max: 1500, note: "Sensor counts.", when: function (get) { return get("cal_enabled"); } },
                { key: "cal_ref_clench", label: "Reference clench", min: 0, max: 1500, note: "Sensor counts.", when: function (get) { return get("cal_enabled"); } },
            ],
        },
        {
            title: "Orgasm detector", items: [
                { key: "od_mode", label: "Detection Mode", note: "Auto uses both rules; the others use one. Settings a mode does not use are hidden." },
                { key: "od_detection_armed", label: "Report detections", note: "Off: the detector still runs, but reports nothing." },
                { key: "od_arousal_gate_percent", label: "Arousal Gate", min: 0, max: 100, note: "Percent of the limit arousal must reach before a clench is watched for, and again when a long clench is reported (half for a rhythm)." },
                { key: "od_sustained_threshold", label: "Sustained Threshold", min: 0, max: 1000, note: "How far above rest the pressure must rise to count as a clench." },
                { key: "od_sustained_fallback_ms", label: "Sustained Fallback", min: 0, max: 15000, step: 100, note: "ms: a clench this long is reported as an orgasm if arousal is still at Arousal Gate (Auto, Sustained Only), and Clench Boost ends.", when: function (get) { var m = get("od_mode"); return (m !== MODE_RHYTHMIC && m !== MODE_SERIES) || get("od_clench_arousal_boost"); } },
                { key: "od_sustained_dropout_ms", label: "Sustained Dropout", min: 0, max: 3000, step: 50, note: "ms the pressure may dip during a clench without it starting again." },
                { key: "od_peak_min_amplitude", label: "Peak Min Amplitude", min: 0, max: 400, note: "The smallest rise that counts as one contraction." },
                { key: "od_rhythmic_min_peaks", label: "Rhythmic Min Peaks", min: 2, max: 8, note: "Contractions in a regular series before an orgasm is reported.", when: function (get) { return get("od_mode") !== MODE_SUSTAINED; } },
                { key: "od_rhythmic_interval_min_ms", label: "Rhythm Interval Min", min: 0, max: 3000, step: 50, note: "ms: the shortest time between two contractions.", when: function (get) { return get("od_mode") !== MODE_SUSTAINED; } },
                { key: "od_rhythmic_interval_max_ms", label: "Rhythm Interval Max", min: 0, max: 5000, step: 50, note: "ms: the longest time between two contractions.", when: function (get) { return get("od_mode") !== MODE_SUSTAINED; } },
                { key: "od_rhythmic_interval_variance_ms", label: "Rhythm Variance", min: 0, max: 2000, step: 50, note: "ms: how uneven the spacing may be.", when: function (get) { return get("od_mode") !== MODE_SUSTAINED; } },
                { key: "od_rhythmic_timeout_ms", label: "Rhythm Timeout", min: 0, max: 6000, step: 50, note: "ms without a contraction after which the series is over.", when: function (get) { return get("od_mode") !== MODE_SUSTAINED; } },
                { key: "od_series_min_rise", label: "Series Min Rise", min: 0, max: 600, note: "Series mode: the smallest rise that counts as one contraction. 0: Peak Min Amplitude.", when: function (get) { return get("od_mode") === MODE_SERIES; } },
                { key: "od_series_max_width_ms", label: "Series Max Width", min: 200, max: 2000, step: 50, note: "Series mode: ms, the widest a contraction may be at half its height.", when: function (get) { return get("od_mode") === MODE_SERIES; } },
                { key: "od_series_context_gate", label: "Series Gate", note: "Series mode: report only while automatic mode had the motor on in the last 15 s.", when: function (get) { return get("od_mode") === MODE_SERIES; } },
                { key: "od_relax_gate", label: "Relax Gate", note: "A contraction counts only after the pressure came back near rest." },
                { key: "od_relax_gate_counts", label: "Relax Gate Level", min: 0, max: 500, note: "How near rest the pressure must come. Lower is stricter.", when: function (get) { return get("od_relax_gate") || get("od_mode") === MODE_SERIES; } },
                { key: "od_episode_tracking", label: "Episode Tracking", note: "Contractions keep a clench going even under the threshold." },
                { key: "od_recovery_ms", label: "Recovery Time", min: 0, max: 10000, step: 100, note: "ms back near rest after a report before watching again." },
                { key: "od_auto_rezero_ms", label: "Auto Re-zero", min: 0, max: 300000, step: 1000, note: "ms: un-stick a detector held away from rest this long. 0: off; otherwise 30000 or more." },
                { key: "od_auto_rezero_before_orgasm", label: "Re-zero before an orgasm", note: "Also re-zero before an orgasm has been reported.", when: function (get) { return get("od_auto_rezero_ms") > 0; } },
            ],
        },
        {
            title: "Motor and cooldown", items: [
                { special: "allAuto" },
                { key: "vibration_mode", label: "Vibration Mode" },
                { key: "cooldown_delay_ms", label: "Cooldown Delay", min: 0, max: 30000, step: 100, note: "ms of pause after a stop before the motor restarts." },
                { key: "cooldown_random_ms", label: "Cooldown Jitter", min: 0, max: 30000, step: 100, note: "Up to this many ms added at random to each cooldown. Where the recording does not show it, the replay uses half." },
            ],
        },
        {
            title: "Motor speed (the motor line only)",
            note: "The replay's pressure is the recorded one, so the motor's speed does not change when it stops or when an orgasm is reported: these only change the motor line. Exception: with Max Speed at 0 the motor never runs, so nothing is stopped.",
            items: [
                { key: "motor_max_speed", label: "Motor Max Speed", min: 0, max: 255, note: "Top of the automatic ramp (0-255)." },
                { key: "motor_min_speed", label: "Motor Min Speed", min: 0, max: 255, note: "Bottom of the automatic ramp (0-255)." },
                { key: "motor_ramp_time_s", label: "Motor Ramp Time", min: 0, max: 300, note: "The ramp takes about 1.4 times this many seconds." },
            ],
        },
        { title: "Other settings the control code reads", rest: true, items: [] },
    ];

    // Read by the control code but with no effect on a replay, so not offered:
    // update_frequency_hz: the replay steps once per recorded row, whatever the rate.
    // inflation_target_percent: only the inflation check on the device's screen.
    var NOT_USED = ["update_frequency_hz", "inflation_target_percent"];

    var state = {
        core: null, info: null, meta: null,
        recording: null, // {name, bytes}
        config: null, // {name, text}
        rec: null, base: null,
        overrides: {}, follow: false, followDefault: false, allAuto: false,
        changeOptions: [], checked: null,
        res: null, outcome: null, settings: null,
        runs: 0,
    };
    var controls = {}; // key -> {item, show(value, baseValue)}
    var special = {};
    var conditional = []; // {node, key, when}: the controls shown only while they matter
    var chart = null;
    var pending = false;

    // ---- start ----

    function bytesOf(id) {
        var text = $(id).textContent.trim();
        var raw = atob(text);
        var out = new Uint8Array(raw.length);
        for (var i = 0; i < raw.length; i++) out[i] = raw.charCodeAt(i);
        return out;
    }

    // The page's name in the top line leads back to the project's start page, where there is one: the
    // site has this page at .../replay/ and .../replay/test/, next to .../start/.
    function linkBack() {
        var at = /^(.*)\/replay\/(test\/)?(index\.html)?$/.exec(location.pathname);
        if (!at || location.protocol === "file:") return;
        $("back").href = at[1] + "/start/";
        $("back").hidden = false;
    }

    function start() {
        linkBack();
        state.meta = JSON.parse($("replay-meta").textContent);
        $("version").textContent = "Built from firmware " + state.meta.firmware + " (" + state.meta.commit + ").";
        $("built-from").textContent = state.meta.firmware + " (" + state.meta.commit + ")";
        $("control-id").textContent = state.meta.controlId;
        $("open-loop").textContent = L.OPEN_LOOP;
        $("not-advice").textContent = L.NOT_ADVICE;
        chart = new ReplayChart($("chart"), readout);
        // On a narrow screen the legend starts folded, to leave the room to the charts, and it
        // folds again whenever the screen becomes narrow.
        if (window.matchMedia) {
            var narrow = window.matchMedia("(max-width: 1039px)");
            if (narrow.matches) $("legend-box").open = false;
            var fold = function () {
                if (narrow.matches) $("legend-box").open = false;
            };
            if (narrow.addEventListener) narrow.addEventListener("change", fold);
            else if (narrow.addListener) narrow.addListener(fold);
        }
        // The sticky chart covers the top of a narrow screen: what is scrolled to or focused (a
        // setting) is placed below it, not under it (style.css, scroll-padding-top).
        if (window.ResizeObserver) {
            new ResizeObserver(function () {
                document.documentElement.style.setProperty("--sticky-h", $("charts").offsetHeight + "px");
            }).observe($("charts"));
        }
        listen();
        return ReplayCore.load(bytesOf("replay-wasm")).then(function (core) {
            state.core = core;
            var said = core.run(["info"], null);
            if (said.code !== 0) throw new Error("the control code did not start: " + said.err);
            state.info = L.parseInfo(new TextDecoder().decode(said.out), state.meta.controlKeys);
            buildControls();
            document.body.dataset.ready = "1";
            open(); // files chosen while the control code was still loading
        }).catch(function (error) {
            fail("This page could not start the control code (" + (error && error.message || error) +
                "). It needs a browser with WebAssembly: a current Firefox, Chrome, Edge or Safari.");
        });
    }

    function fail(message) {
        var box = $("error");
        box.textContent = message;
        box.hidden = !message;
    }

    // ---- the files ----

    function listen() {
        // A fault in the page itself (not in the files given): said, not swallowed.
        var broken = function (what) {
            fail("Something went wrong in this page, and what is shown may be out of date: " + what +
                ". Reload the page; if it happens again with the same files, the command line tool " +
                "(doc/Replay.md) reads them too.");
        };
        window.addEventListener("error", function (event) {
            broken(event.message || "an error");
        });
        window.addEventListener("unhandledrejection", function (event) {
            broken(String(event.reason && event.reason.message || event.reason));
        });
        $("file-recording").addEventListener("change", function () {
            if (this.files[0]) take([this.files[0]], "recording");
        });
        $("file-config").addEventListener("change", function () {
            if (this.files[0]) take([this.files[0]], "config");
        });
        $("assume").addEventListener("change", open);
        $("example").addEventListener("click", example);
        if ($("replay-example").textContent.trim() === "null") {
            $("example-box").hidden = true;
            $("example-note").hidden = true;
        }
        var dragging = 0;
        document.addEventListener("dragenter", function (event) {
            event.preventDefault();
            dragging++;
            document.body.classList.add("dropping");
        });
        document.addEventListener("dragleave", function () {
            if (--dragging <= 0) document.body.classList.remove("dropping");
        });
        document.addEventListener("dragover", function (event) {
            event.preventDefault();
        });
        document.addEventListener("drop", function (event) {
            event.preventDefault();
            dragging = 0;
            document.body.classList.remove("dropping");
            if (event.dataTransfer && event.dataTransfer.files.length) {
                take(Array.prototype.slice.call(event.dataTransfer.files));
            }
        });
        $("reset").addEventListener("click", function () {
            state.overrides = {};
            state.follow = state.followDefault;
            state.allAuto = false;
            changed();
        });
        $("changes").addEventListener("change", function () {
            if (state.rec) baseline(false);
        });
        $("zoom-in").addEventListener("click", function () {
            chart.zoom(0.5);
        });
        $("zoom-out").addEventListener("click", function () {
            chart.zoom(2);
        });
        $("zoom-all").addEventListener("click", function () {
            chart.reset();
        });
        $("stop-prev").addEventListener("click", function () {
            chart.jump(-1);
        });
        $("stop-next").addEventListener("click", function () {
            chart.jump(1);
        });
        $("save-rows").addEventListener("click", saveRows);
        $("repairs-close").addEventListener("click", function () {
            $("repairs").hidden = true;
        });
    }

    /** The names of the files in use, on the two pickers. */
    function showFiles() {
        var show = function (id, file, empty) {
            var box = $(id);
            box.textContent = "";
            if (file) box.textContent = file.name;
            else box.innerHTML = empty;
            box.parentNode.classList.toggle("chosen", !!file);
        };
        show("name-recording", state.recording, "Choose a <code>log-….csv</code>");
        show("name-config", state.config, state.recording ? "None: the firmware's defaults. Choose <code>config.json</code>"
            : "Choose <code>config.json</code>");
    }

    /** Files chosen or dropped. as: "recording" or "config"; without it the name decides. */
    function take(files, as) {
        var kindOf = function (file) {
            return as || (/\.json$/i.test(file.name) ? "config" : "recording");
        };
        if (!$("example-badge").hidden && files.slice(0, 2).some(function (file) { return kindOf(file) === "recording"; })) {
            // Your own recording replaces the example, and the example's settings go with it.
            $("example-badge").hidden = true;
            state.config = null;
            $("file-config").value = "";
        }
        var jobs = files.slice(0, 2).map(function (file) {
            var kind = kindOf(file);
            // Not read at all when too large: a card holds hours of recording in a few MB.
            if (file.size > L.MAX_FILE_BYTES || (kind === "config" && file.size > 1048576)) {
                return Promise.reject(new Error(file.name + " is " + Math.round(file.size / 1e6) + " MB: larger " +
                    "than any " + (kind === "config" ? "config.json" : "recording (" + (L.MAX_FILE_BYTES / 1048576) +
                    " MB at most; an hour of recording is about 5 MB)") + ". Is it the right file?"));
            }
            return file.arrayBuffer().then(function (buffer) {
                if (kind === "config") state.config = { name: file.name, text: new TextDecoder().decode(buffer) };
                else {
                    state.recording = { name: file.name, bytes: new Uint8Array(buffer) };
                    $("changes").value = "";
                    $("assume").value = "";
                    $("assume-box").hidden = true;
                }
            });
        });
        Promise.all(jobs).then(open, function (error) {
            showFiles();
            fail("The file could not be read: " + error.message);
        });
    }

    function example() {
        if (!window.DecompressionStream) {
            fail("This browser is too old to unpack the built-in example (it needs Safari 16.4, or a recent Chrome, Edge or Firefox). " +
                "Your own recording and config.json still work.");
            return;
        }
        var data = JSON.parse($("replay-example").textContent);
        var raw = atob(data.recording);
        var packed = new Uint8Array(raw.length);
        for (var i = 0; i < raw.length; i++) packed[i] = raw.charCodeAt(i);
        var stream = new Blob([packed]).stream().pipeThrough(new DecompressionStream("gzip"));
        new Response(stream).arrayBuffer().then(function (buffer) {
            state.recording = { name: "example recording (made up, not a person's)", bytes: new Uint8Array(buffer) };
            state.config = { name: "the example's config.json", text: data.config };
            $("example-badge").hidden = false;
            $("file-recording").value = "";
            $("file-config").value = "";
            $("changes").value = "";
            $("assume").value = "";
            $("assume-box").hidden = true;
            open();
        });
    }

    /** Read what has been chosen, check it, and show the first replay. */
    function open() {
        if (!state.info) return;
        fail("");
        showFiles();
        if (!state.recording) {
            if (state.config) $("about").textContent = "Settings: " + state.config.name + ". Now choose the recording.";
            return;
        }
        // A large file takes a moment to read: say so first, and let the page show it.
        if (state.recording.bytes.length > 4 * 1048576 && !state.reading) {
            state.reading = true;
            $("about").textContent = "Reading " + state.recording.name + " (" +
                Math.round(state.recording.bytes.length / 1e6) + " MB)…";
            setTimeout(function () {
                try {
                    open();
                } finally {
                    state.reading = false;
                }
            }, 30);
            return;
        }
        try {
            // Read with repairs: a damaged line is skipped and counted, not a reason to refuse the file.
            state.rec = L.loadRecording(state.recording.bytes, state.recording.name, state.info, $("assume").value || null,
                { strict: false });
            state.base = L.loadSettings(state.config ? state.config.text : null, state.config ? state.config.name : "", state.info);
        } catch (error) {
            if (!(error instanceof L.ReplayError)) throw error;
            if (error.needsMode) $("assume-box").hidden = false;
            state.rec = null;
            $("banner").hidden = true;
            $("repairs").hidden = true;
            $("work").hidden = true;
            $("about").textContent = "";
            document.body.classList.remove("loaded");
            fail(error.message);
            return;
        }
        state.overrides = {};
        state.allAuto = false;
        $("work").hidden = false;
        document.body.classList.add("loaded");
        about();
        repairs();
        baseline(true);
        document.body.dataset.loaded = String((Number(document.body.dataset.loaded) || 0) + 1);
    }

    function about() {
        var rec = state.rec, base = state.base;
        var box = $("about");
        box.textContent = "";
        var seconds = (rec.ms[rec.count - 1] - rec.ms[0]) / 1000;
        var modes = rec.modes();
        var parts = modes.slice(0, 8).map(function (mode, k) {
            var end = k + 1 < modes.length ? rec.ms[modes[k + 1][0]] : rec.ms[rec.count - 1];
            return mode[1] + " " + L.clock(rec.ms[mode[0]]) + "-" + L.clock(end);
        });
        var counts = {};
        rec.eventRows(L.EVENTS).concat(rec.marks()).forEach(function (item) {
            counts[item[1]] = (counts[item[1]] || 0) + 1;
        });
        var listed = Object.keys(counts).sort().map(function (name) {
            return counts[name] + " " + name;
        });
        var lines = [
            ["Recording", rec.name],
            ["Length", L.clock(rec.ms[rec.count - 1] - rec.ms[0]) + ", " + rec.count + " rows, " +
                L.fixed1(seconds > 0 ? (rec.count - 1) / seconds : 0) + " rows a second" +
                (rec.kind === "full" ? "" : " (older format: " + rec.kind + ")")],
            ["Modes", parts.join(", ") + (modes.length > 8 ? " ..." : "")],
            ["Recorded events", listed.join(", ") || "none"],
            ["Settings", base.source],
        ];
        var list = el("dl");
        lines.forEach(function (line) {
            list.appendChild(el("dt", { text: line[0] }));
            list.appendChild(el("dd", { text: line[1] }));
        });
        box.appendChild(list);
        rec.notes.concat(base.notes).forEach(function (note) {
            box.appendChild(el("p", { class: "note", text: "Note: " + note }));
        });
    }

    /** "Read with repairs": what was skipped or repaired, the restarts and gaps. Dismissable. */
    function repairs() {
        var rec = state.rec;
        var summary = L.repairSummary(rec);
        var version = L.versionNote(rec, state.meta.firmware === "unknown" ? null : state.meta.firmware);
        var box = $("repairs");
        box.hidden = !summary && !version;
        $("repairs-version").hidden = !version;
        $("repairs-version").textContent = version || "";
        $("repairs-repaired").hidden = !summary;
        $("repairs-details").hidden = !summary;
        if (!summary) return;
        var parts = [];
        if (summary.skipped) parts.push(summary.skipped + " damaged line" + (summary.skipped > 1 ? "s" : "") + " skipped");
        if (summary.repaired) parts.push(summary.repaired + " row" + (summary.repaired > 1 ? "s" : "") + " repaired");
        if (summary.restarts) parts.push(summary.restarts + " restart" + (summary.restarts > 1 ? "s" : ""));
        if (summary.gaps) parts.push(summary.gaps + " gap" + (summary.gaps > 1 ? "s" : ""));
        $("repairs-text").textContent = "Read with repairs: " + parts.join(", ") + ". " + rec.count + " rows read." +
            (rec.segments.length > 1 ? " Each part is replayed from a fresh start; the breaks are hatched on the chart." : "");
        $("repairs-lines").textContent = summary.lines.slice(1).map(function (line) {
            return line.replace(/^ {2}/, "");
        }).join("\n");
        $("repairs-details").open = false;
    }

    // ---- running ----

    function run(settings, options) {
        return L.replayRecording(state.rec, settings, options, function (args, input) {
            var done = state.core.run(args, input);
            if (done.code !== 0) {
                throw new L.ReplayError("the replay failed: " + done.err.trim().replace(/^replay-host: /, ""));
            }
            return done.out;
        });
    }

    /** The check of the recording as it is (with the changes listed for it), then the replay. */
    function baseline(first) {
        var box = $("changes-error");
        box.hidden = true;
        state.changeOptions = [];
        try {
            state.changeOptions = L.changeOptions($("changes").value, state.base);
        } catch (error) {
            if (!(error instanceof L.ReplayError)) throw error;
            box.textContent = error.message;
            box.hidden = false;
            $("changes-box").open = true;
        }
        try {
            state.checked = L.checkRecording(state.rec, state.base, state.changeOptions, run);
        } catch (error) {
            if (!(error instanceof L.ReplayError)) throw error;
            box.textContent = error.message;
            box.hidden = false;
            $("changes-box").open = true;
            state.changeOptions = [];
            state.checked = L.checkRecording(state.rec, state.base, [], run);
        }
        // A limit that is not the settings' is in the recording: the replay takes it from there.
        var wasDefault = state.follow === state.followDefault;
        state.followDefault = state.checked.check.thresholdRows > 0;
        if (first || wasDefault) state.follow = state.followDefault;
        banner();
        changed(first);
    }

    function banner() {
        var checked = state.checked, rec = state.rec;
        var box = $("banner");
        box.hidden = false;
        box.className = "banner " + checked.verdict;
        var badge, title, text;
        if (checked.verdict === "pass") {
            badge = "PASS";
            title = "The replay reproduces this recording.";
            text = "What-if runs start from a replay that is known to be right.";
        } else if (checked.verdict === "pass-limit") {
            badge = "PASS with the recorded limit";
            title = "The replay reproduces this recording once the limit is taken from it.";
            text = "";
            if (checked.stretches.length === 1) {
                text += "The recording has the limit at " + checked.stretches[0][1] + " throughout, the settings give " +
                    checked.settingsLimit + ": the Arousal Limit was changed after the recording, or the config.json " +
                    "is from another day.";
            } else {
                text += "It changes during the recording (the knob, an app or a plugin): " +
                    checked.stretches.slice(0, 8).map(function (stretch) {
                        return stretch[1] + " from " + L.clock(rec.ms[stretch[0]]);
                    }).join(", ") + (checked.stretches.length > 8 ? " ..." : "") + ".";
            }
        } else {
            badge = "FAIL";
            title = "The replay does not reproduce this recording.";
            text = "What-if results for it are not to be trusted until the cause below is found.";
        }
        $("verdict-badge").textContent = badge;
        $("verdict-title").textContent = title;
        var verdict = $("verdict-text");
        verdict.textContent = text;
        var old = box.querySelector("ul");
        if (old) old.remove();
        var points = [];
        checked.check.hints.forEach(function (hint) {
            points.push(hint.text + " If it was changed during the recording, add the line " + hint.seconds +
                ":motor_max_speed=" + hint.value + " under \"Settings changed during the recording\", below (the time of the " +
                "change, at the latest); if after, the config.json is not the recording's.");
        });
        if (checked.verdict === "fail") {
            points.push("Usual cause: the config.json is not the one the recording was made with (a setting was " +
                "changed since, or during the recording: see \"Settings changed during the recording\", below).");
            points.push("Or the recording was made by a firmware version whose control code differs from this " +
                "page's (built from firmware " + state.meta.firmware + "): use the page built from that version." +
                (state.rec.recordedVersion ? " The recording names firmware " + state.rec.recordedVersion + "." : ""));
            points.push("Or rows are missing from the file.");
        }
        if (points.length) {
            box.insertBefore(el("ul", { class: "small" }, points.map(function (point) {
                return el("li", { text: point });
            })), box.querySelector("details"));
        }
        var lines = checked.check.lines.slice();
        if (checked.followed) {
            lines.push("", "Again, with the limit taken from the recording:");
            lines = lines.concat(checked.followed.lines);
        }
        $("check-lines").textContent = lines.join("\n");
        box.querySelector("details").open = checked.verdict === "fail";
    }

    /** The settings of the replay shown: the file's, with what was changed here. */
    function current() {
        var settings = state.base.copy();
        Object.keys(state.overrides).forEach(function (key) {
            settings.set(key, state.overrides[key]);
        });
        return settings;
    }

    function changed(resetView) {
        if (pending) {
            pending.resetView = pending.resetView || resetView;
            return;
        }
        pending = { resetView: resetView };
        requestAnimationFrame(function () {
            var how = pending;
            pending = false;
            replay(how.resetView);
        });
    }

    function replay(resetView) {
        if (!state.rec) return;
        var settings = current();
        var options = state.changeOptions.slice();
        if (state.follow) options.push("--follow-limit=1");
        if (state.allAuto) options.push("--force-mode=auto");
        syncControls(settings);
        var summary = $("summary");
        try {
            state.res = run(settings, options);
        } catch (error) {
            if (!(error instanceof L.ReplayError)) throw error;
            summary.textContent = "";
            summary.appendChild(el("div", { class: "error", text: error.message }));
            return;
        }
        state.settings = settings;
        state.outcome = new L.Outcome(state.rec, state.res);
        // The stops with the shortest and the longest random part of the cooldowns that the
        // recording does not have (the replay gives them half).
        var spread = settings.get("cooldown_random_ms"), range = null;
        if (spread > 1) {
            var counts = [0, spread - 1].map(function (value) {
                return run(settings, options.concat(["--jitter-other=" + value])).eventRows(["denial"]).length;
            });
            range = [Math.min(counts[0], counts[1]), Math.max(counts[0], counts[1])];
        }
        chart.setData({ rec: state.rec, res: state.res, outcome: state.outcome }, !resetView);
        results(range);
        state.runs++;
        document.body.dataset.runs = String(state.runs);
    }

    // ---- what the replay did ----

    function describeChanges() {
        var base = state.base, info = state.info;
        var parts = Object.keys(state.overrides).map(function (key) {
            var show = function (value) {
                if (info.settings[key].kind === "bool") return value ? "on" : "off";
                return String(value);
            };
            return key + " " + show(base.get(key)) + " → " + show(current().get(key));
        });
        if (state.follow !== state.followDefault) {
            parts.push(state.follow ? "the limit taken from the recording" : "one limit for the whole recording, not the recorded one");
        }
        if (state.allAuto) parts.push("automatic mode for the whole recording");
        return parts;
    }

    function results(range) {
        var rec = state.rec, res = state.res, outcome = state.outcome;
        var parts = describeChanges();
        $("changed").textContent = parts.length
            ? "What if: " + parts.join("; ") + "."
            : "No setting changed: this is the replay the check compares with the recording.";
        $("changed").classList.toggle("some", parts.length > 0);
        $("reset").disabled = !parts.length;
        compare(range);

        var summary = $("summary");
        summary.textContent = "";
        var say = function (text) {
            summary.appendChild(el("p", { text: text }));
        };
        var stops = "Stops (denials): " + outcome.stops.length + " in the replay, " + outcome.recordedStops.length + " in the recording.";
        if (range && (range[0] !== outcome.stops.length || range[1] !== outcome.stops.length)) {
            stops += " (" + range[0] + " to " + range[1] + ", depending on the random part of the cooldowns the " +
                "recording does not have; the table gives each of them half of cooldown_random_ms.)";
        }
        say(stops);
        if (outcome.permits.length) {
            say("Permits (the vibration mode carried on at the limit): " + outcome.permits.length + ".");
        }
        var times = function (rows) {
            return rows.length ? " at " + rows.join(", ") : "";
        };
        say("Orgasm reports (orgasm_start): " + outcome.reports.length + " in the replay" +
            times(outcome.reports.map(function (i) {
                return L.clock(rec.ms[i]) + " (" + (res.events[i].indexOf("series") >= 0 ? "series" : res.modeUsed[i] === 82 ? "rhythm" : "hold") + ")";
            })) + ", " + outcome.recordedReports.length + " in the recording" +
            times(outcome.recordedReports.map(function (item) {
                return L.clock(rec.ms[item[0]]);
            })) + ".");
        say("Clench starts (edge_start): " + outcome.edges.length + ".");
        if (outcome.autoMs) {
            say("Motor on for " + outcome.motorPercent() + "% of the " + L.clock(outcome.autoMs) + " in automatic mode.");
        } else {
            say("No automatic mode in this recording: nothing stops the motor. Turn on \"Automatic mode for the " +
                "whole recording\" (Motor and cooldown) to ask what automatic mode would have done with this pressure.");
        }
        if (rec.segments.length > 1) {
            say("Note: orgasm reports and clench starts are listed only where the detector's state is known: " +
                rec.segments.map(function (seg, k) {
                    var sync = res.syncs[k];
                    return L.clock(rec.ms[seg.first]) + "-" + L.clock(rec.ms[seg.end - 1]) + " " +
                        (sync === null ? "not followed" : "from " + L.clock(rec.ms[sync]));
                }).join("; ") + ".");
        } else if (res.sync === null) {
            say("Note: the detector's state could not be followed (the recording never shows it at rest): " +
                "orgasm reports and clench starts are not listed.");
        } else if (res.sync > 0) {
            say("Note: orgasm reports and clench starts are listed from " + L.clock(rec.ms[res.sync]) +
                " on, where the detector's state is known.");
        }
        L.nearBreaks(rec).forEach(function (text) {
            say("Note: " + text);
        });

        var table = $("stops");
        table.textContent = "";
        var rows = outcome.stopTable();
        if (rows.length) {
            var head = ["#", "time", "arousal / limit", "motor", "nearest mark", "nearest recorded stop", "nearest recorded orgasm"];
            table.appendChild(el("thead", {}, [el("tr", {}, head.map(function (name) {
                return el("th", { scope: "col", text: name });
            }))]));
            table.appendChild(el("tbody", {}, rows.map(function (row) {
                return el("tr", {}, row.map(function (cell) {
                    return el("td", { text: cell });
                }));
            })));
        }
        var inForce = special.inForce;
        if (inForce) {
            inForce.textContent = "In force at the start of this replay: " + res.threshold[0] +
                (state.follow ? " (from the recording)." : ".");
        }
    }

    /** The counts above the chart: the replay (in colour) against the recording (grey). The same
     *  numbers as the sentences of the summary, only laid out to be read at a glance. */
    function compare(range) {
        var outcome = state.outcome;
        var box = $("compare");
        box.textContent = "";
        var stat = function (what, now, was, more) {
            var differs = was !== null && now !== was;
            var nums = [el("span", { class: "now", text: String(now) })];
            if (was !== null) {
                if (differs) {
                    var delta = now - was;
                    nums.push(el("span", { class: "delta", text: (delta > 0 ? "+" : "\u2212") + Math.abs(delta) }));
                }
                nums.push(el("span", { class: "was", text: "recorded " + was }));
            }
            var kids = [el("span", { class: "what", text: what }), el("span", { class: "nums" }, nums)];
            if (more) kids.push(el("span", { class: "more", text: more }));
            box.appendChild(el("div", { class: "stat" + (differs ? " differs" : "") }, kids));
        };
        var spread = range && (range[0] !== outcome.stops.length || range[1] !== outcome.stops.length)
            ? range[0] + " to " + range[1] + " with other random cooldowns" : "";
        stat("Stops", outcome.stops.length, outcome.recordedStops.length, spread);
        stat("Orgasm reports", outcome.reports.length, outcome.recordedReports.length, "");
        if (outcome.autoMs) {
            stat("Motor on", outcome.motorPercent() + "%", null, "of " + L.clock(outcome.autoMs) + " in automatic mode");
        } else {
            stat("Motor on", "\u2013", null, "no automatic mode");
        }
    }

    var CONTROL_NAMES = { "-1": "not automatic", 0: "running", 1: "cooldown", 2: "resuming" };

    function readout(row) {
        var rec = state.rec, res = state.res;
        var box = $("readout");
        box.textContent = "";
        if (!rec || !res || row < 0 || row >= rec.count) return;
        var add = function (name, value, was) {
            var item = el("span", {}, [name + " ", el("b", { text: String(value) })]);
            if (was !== undefined && was !== value) item.appendChild(el("span", { class: "was", text: " (recorded " + was + ")" }));
            box.appendChild(item);
        };
        add("time", L.clock(rec.ms[row]));
        add("pressure", rec.pressure[row]);
        add("arousal", res.arousal[row], rec.arousal[row]);
        add("limit", res.threshold[row], rec.threshold[row]);
        add("motor", res.motor[row], rec.motor[row]);
        add("detector", state.info.states[res.state[row]] || res.state[row]);
        add("control", CONTROL_NAMES[res.ctl[row]]);
        // Events within a few rows of the pointer.
        var near = [];
        for (var i = Math.max(row - 3, 0); i <= Math.min(row + 3, rec.count - 1); i++) {
            res.events[i].forEach(function (name) {
                if (L.EVENTS.indexOf(name) >= 0) near.push(name);
            });
            rec.events[i].forEach(function (name) {
                if (L.MODES.indexOf(name) < 0 && res.events[i].indexOf(name) < 0) near.push(name + " (recorded)");
            });
        }
        if (near.length) add("events", near.join(", "));
    }

    function saveRows() {
        var rec = state.rec, res = state.res;
        if (!rec || !res) return;
        var names = { 0: "running", 1: "cooldown", 2: "resuming", "-1": "" };
        var lines = [state.info.header + ",control,recorded_arousal,recorded_motor,recorded_events"];
        for (var i = 0; i < rec.count; i++) {
            lines.push([
                rec.ms[i], rec.pressure[i], res.avg[i], res.arousal[i], res.motor[i], res.threshold[i],
                res.state[i], String.fromCharCode(res.modeUsed[i]), res.baseline[i], res.sustained[i],
                res.peaks[i], res.interval[i], res.events[i].join("|"), names[res.ctl[i]], rec.arousal[i],
                rec.motor[i], rec.events[i].join("|"),
            ].join(","));
        }
        var url = URL.createObjectURL(new Blob([lines.join("\n") + "\n"], { type: "text/csv" }));
        var link = el("a", { href: url, download: "replayed-rows.csv" });
        document.body.appendChild(link);
        link.click();
        link.remove();
        setTimeout(function () {
            URL.revokeObjectURL(url);
        }, 1000);
    }

    // ---- the settings ----

    /** A value typed or slid for one setting. Gives null, or why it cannot be used. */
    function override(key, text) {
        var probe = state.base.copy();
        try {
            probe.set(key, text);
        } catch (error) {
            if (!(error instanceof L.ReplayError)) throw error;
            return error.message.replace("setting " + key + ": ", "");
        }
        if (probe.get(key) === state.base.get(key)) delete state.overrides[key];
        else state.overrides[key] = probe.values[key];
        changed();
        return null;
    }

    function buildControls() {
        var info = state.info;
        var root = $("controls");
        root.textContent = "";
        conditional = [];
        var placed = {};
        GROUPS.forEach(function (group) {
            group.items.forEach(function (item) {
                if (item.key) placed[item.key] = true;
            });
        });
        GROUPS.forEach(function (group) {
            var items = group.items;
            if (group.rest) {
                items = info.controlKeys.filter(function (key) {
                    return !placed[key] && NOT_USED.indexOf(key) < 0 && info.settings[key].kind !== "string";
                }).map(function (key) {
                    return { key: key, label: key };
                });
            }
            var body = [];
            items.forEach(function (item) {
                var node = item.special ? buildSpecial(item.special)
                    : info.settings[item.key] && info.settings[item.key].kind !== "string" ? buildControl(item) : null;
                if (node) body.push(node);
                if (node && item.when) conditional.push({ node: node, key: item.key || null, when: item.when });
            });
            if (!body.length) return;
            var head = [el("summary", {}, [group.title, el("span", { class: "count" })])];
            if (group.note) head.push(el("p", { class: "note group-note", text: group.note }));
            var box = el("details", { class: "group" }, head.concat(body));
            if (group.open) box.open = true;
            root.appendChild(box);
        });
    }

    function buildControl(item) {
        var key = item.key;
        var spec = state.info.settings[key];
        var names = state.info.enums[key];
        var id = "set-" + key;
        var node = el("div", { class: "item", "data-key": key });
        var undo = el("button", { type: "button", class: "small undo", "aria-label": "Back to the recording's value" }, ["↺"]);
        var bad = el("div", { class: "bad", role: "alert" });
        undo.addEventListener("click", function () {
            delete state.overrides[key];
            bad.textContent = "";
            changed();
        });
        var apply = function (text) {
            bad.textContent = override(key, text) || "";
        };
        var show;
        if (spec.kind === "bool") {
            var box = el("input", { type: "checkbox", id: id });
            box.addEventListener("change", function () {
                apply(box.checked ? "true" : "false");
            });
            node.appendChild(el("div", { class: "inputs" }, [
                el("label", { class: "check", for: id }, [box, el("span", { text: item.label })]),
                el("span", { style: "margin-left:auto" }), undo,
            ]));
            node.classList.add("switch");
            show = function (value) {
                box.checked = !!value;
            };
        } else {
            node.appendChild(el("div", { class: "label" }, [
                el("label", { for: id, class: item.label === key ? "key" : "", text: item.label }),
            ]));
            var choices = item.choices || null;
            if (names) {
                choices = {};
                Object.keys(names).forEach(function (name) {
                    choices[names[name]] = names[name] + ": " + name.replace(/_/g, " ");
                });
            }
            if (choices) {
                var select = el("select", { id: id }, Object.keys(choices).map(function (value) {
                    return el("option", { value: value, text: choices[value] });
                }));
                select.addEventListener("change", function () {
                    apply(select.value);
                });
                node.appendChild(el("div", { class: "inputs" }, [select, undo]));
                show = function (value) {
                    if (!select.querySelector("option[value=\"" + value + "\"]")) {
                        select.appendChild(el("option", { value: String(value), text: String(value) }));
                    }
                    select.value = String(value);
                };
            } else {
                var number = el("input", { type: "number", id: id, inputmode: "numeric", step: String(item.step || 1) });
                var inputs = [number, undo];
                var slider = null;
                if (item.max !== undefined) {
                    slider = el("input", {
                        type: "range", min: String(item.min), max: String(item.max), step: String(item.step || 1),
                        "aria-label": item.label + " (slider)", tabindex: "-1",
                    });
                    slider.addEventListener("input", function () {
                        number.value = slider.value;
                        apply(slider.value);
                    });
                    inputs.unshift(slider);
                }
                number.addEventListener("input", function () {
                    if (number.value.trim() === "") return;
                    apply(number.value);
                });
                number.addEventListener("blur", function () {
                    // Back to the value in force, if what was typed could not be used.
                    if (bad.textContent || number.value.trim() === "") {
                        bad.textContent = "";
                        changed();
                    }
                });
                node.appendChild(el("div", { class: "inputs" }, inputs));
                show = function (value, baseValue) {
                    if (slider) {
                        // The slider's range grows to hold the recording's value and the one set.
                        slider.min = String(Math.min(item.min, value, baseValue));
                        slider.max = String(Math.max(item.max, value, baseValue));
                        slider.value = String(value);
                    }
                    if (document.activeElement !== number || Number(number.value) !== value) number.value = String(value);
                };
            }
        }
        // The help, and the setting's name in config.json (as replay.py and the summary name it).
        var help = el("div", { class: "note", id: id + "-help" }, item.note ? [item.note] : []);
        if (item.label !== key) help.appendChild(el("span", { class: "key", text: key }));
        if (help.childNodes.length) {
            node.appendChild(help);
            var field = node.querySelector("#" + id);
            if (field) field.setAttribute("aria-describedby", id + "-help");
        }
        if (key === "sensitivity_threshold") {
            special.inForce = el("div", { class: "note" });
            node.appendChild(special.inForce);
        }
        var device = el("div", { class: "note device" });
        node.appendChild(device);
        node.appendChild(bad);
        controls[key] = { node: node, show: show, undo: undo, device: device };
        return node;
    }

    function buildSpecial(kind) {
        var node = el("div", { class: "item" });
        var id = "special-" + kind;
        if (kind === "follow" || kind === "allAuto") {
            var box = el("input", { type: "checkbox", id: id });
            var text = kind === "follow" ? "Take the limit from the recording" : "Automatic mode for the whole recording";
            var note = el("div", { class: "note" });
            node.appendChild(el("div", { class: "inputs" }, [el("label", { class: "check", for: id }, [box, el("span", { text: text })])]));
            node.appendChild(note);
            box.addEventListener("change", function () {
                state[kind] = box.checked;
                // A limit set here would be ignored while the recording's is used.
                if (kind === "follow" && box.checked) delete state.overrides.sensitivity_threshold;
                changed();
            });
            if (kind === "allAuto") note.textContent = "Whatever mode the recording was in.";
            special[kind] = { node: node, box: box, note: note };
            return node;
        }
        if (kind === "scale") {
            if (!state.info.settings.cal_clench || !state.info.settings.cal_ref_clench) return null;
            var slider = el("input", { type: "range", id: id, min: "50", max: "200", step: "1" });
            var value = el("span", { class: "key" });
            node.appendChild(el("div", { class: "label" }, [el("label", { for: id, text: "Today's clench, as a share of the reference" }), value]));
            node.appendChild(el("div", { class: "inputs" }, [slider]));
            node.appendChild(el("div", { class: "note", text: "Sets the clench of the last calibration. Plays a part only with Limit Scaling on." }));
            slider.addEventListener("input", function () {
                var settings = current();
                var reference = settings.get("cal_ref_clench");
                if (reference <= 0) {
                    reference = 1000;
                    override("cal_ref_clench", String(reference));
                }
                override("cal_clench", String(L.round(reference * Number(slider.value) / 100)));
            });
            special.scale = { node: node, slider: slider, value: value };
            return node;
        }
        return null;
    }

    /** Put every control at the value in force, and mark the ones changed here. */
    function syncControls(settings) {
        var base = state.base;
        Object.keys(controls).forEach(function (key) {
            var control = controls[key];
            var value = settings.get(key), was = base.get(key);
            control.show(value, was);
            var used = L.deviceValue(key, settings);
            control.device.textContent = used === value ? "" : "The device would use " + used + ": it takes 0 or " + used + " and more. The replay uses " + value + ".";
            var isChanged = Object.prototype.hasOwnProperty.call(state.overrides, key);
            control.node.classList.toggle("changed", isChanged);
            var shown = state.info.settings[key].kind === "bool" ? (was ? "on" : "off") : String(was);
            control.undo.title = "Back to " + shown;
            control.undo.setAttribute("aria-label", "Back to " + shown);
        });
        var limit = controls.sensitivity_threshold;
        if (limit) {
            limit.node.classList.toggle("off", state.follow);
            Array.prototype.forEach.call(limit.node.querySelectorAll("input"), function (input) {
                input.disabled = state.follow;
            });
        }
        if (special.follow) {
            special.follow.box.checked = state.follow;
            var stretches = L.limitStretches(state.rec);
            var listed = stretches.slice(0, 8).map(function (stretch) {
                return stretch[1] + " from " + L.clock(state.rec.ms[stretch[0]]);
            }).join(", ") + (stretches.length > 8 ? " ..." : "");
            special.follow.note.textContent = (stretches.length === 1
                ? "The recording has " + stretches[0][1] + " throughout."
                : "The recording has " + listed + ".") +
                (state.follow ? " Turn this off to try one limit for the whole recording." : "");
        }
        if (special.allAuto) special.allAuto.box.checked = state.allAuto;
        if (special.scale) {
            var clench = settings.get("cal_clench"), reference = settings.get("cal_ref_clench");
            var percent = clench > 0 && reference > 0 ? L.round(100 * clench / reference) : 100;
            special.scale.slider.value = String(Math.min(Math.max(percent, 50), 200));
            special.scale.value.textContent = clench > 0 && reference > 0 ? percent + " %" : "no calibration";
        }
        // A setting shown only while it matters: hidden otherwise, unless it was changed here.
        conditional.forEach(function (entry) {
            var changedHere = entry.key && Object.prototype.hasOwnProperty.call(state.overrides, entry.key);
            entry.node.hidden = !(changedHere || entry.when(function (key) {
                return settings.get(key);
            }));
        });
        // How many settings of each group are changed, for the groups that are closed.
        Array.prototype.forEach.call(document.querySelectorAll("#controls .group"), function (group) {
            var count = group.querySelectorAll(".item.changed").length;
            group.querySelector(".count").textContent = count ? count + " changed" : "";
        });
    }

    start();
})();
