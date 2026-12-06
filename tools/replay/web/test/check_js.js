// node check_js.js replay.wasm KEYS.json RECORDING.csv CONFIG.json|defaults [options]
// What the page's code (src/lib.js, src/core.js) makes of a recording, as JSON, for test_web.py
// to set against what replay.py makes of it.
//   --assume auto|manual     the mode, for a file that does not say
//   --set key=value          a setting changed for the run (repeatable)
//   --changes TEXT           the page's "Changed during the recording" box
//   --follow, --all-auto     as the page's switches
//   --tolerant               read the file as the page does (with repairs), not strictly
//   --firmware VERSION       the page's own firmware version, for the note on a recording of another
"use strict";
const crypto = require("crypto");
const fs = require("fs");
const path = require("path");
const ReplayCore = require(path.join(__dirname, "..", "src", "core.js"));
const L = require(path.join(__dirname, "..", "src", "lib.js"));

const argv = process.argv.slice(2);
const [wasm, keysFile, recordingFile, configFile] = argv.splice(0, 4);
const opts = { set: [], changes: "", assume: null, follow: false, allAuto: false, tolerant: false, firmware: null };
while (argv.length) {
    const flag = argv.shift();
    if (flag === "--set") opts.set.push(argv.shift());
    else if (flag === "--changes") opts.changes = argv.shift();
    else if (flag === "--assume") opts.assume = argv.shift();
    else if (flag === "--follow") opts.follow = true;
    else if (flag === "--all-auto") opts.allAuto = true;
    else if (flag === "--tolerant") opts.tolerant = true;
    else if (flag === "--firmware") opts.firmware = argv.shift();
    else throw new Error("unknown option " + flag);
}

ReplayCore.load(fs.readFileSync(wasm)).then(function (core) {
    const out = {};
    try {
        const said = core.run(["info"], null);
        const info = L.parseInfo(new TextDecoder().decode(said.out), JSON.parse(fs.readFileSync(keysFile, "utf8")));
        const rec = L.loadRecording(new Uint8Array(fs.readFileSync(recordingFile)), recordingFile, info, opts.assume,
            { strict: !opts.tolerant });
        const base = L.loadSettings(configFile === "defaults" ? null : fs.readFileSync(configFile, "utf8"), configFile, info);
        const run = function (settings, options) {
            return L.replayRecording(rec, settings, options, function (args, input) {
                const done = core.run(args, input);
                if (done.code !== 0) throw new L.ReplayError("the replay failed: " + done.err.trim());
                return done.out;
            });
        };
        out.controlKeys = info.controlKeys;
        out.rows = rec.count;
        out.kind = rec.kind;
        out.textSha = crypto.createHash("sha256").update(rec.text).digest("hex");
        out.notes = rec.notes.concat(base.notes);
        out.repairs = rec.repairs;
        out.segments = rec.segments.map(function (seg) {
            return [seg.first, seg.end, seg.why, seg.stepMs, seg.offset, seg.line, seg.label()];
        });
        const summary = L.repairSummary(rec);
        out.summary = summary ? summary.lines : [];
        out.nearBreaks = L.nearBreaks(rec);
        out.recordedVersion = rec.recordedVersion;
        out.versionNote = L.versionNote(rec, opts.firmware);
        out.values = base.values;
        const changes = L.changeOptions(opts.changes, base);
        out.changeOptions = changes;
        const checked = L.checkRecording(rec, base, changes, run);
        out.verdict = checked.verdict;
        out.lines = checked.check.lines;
        out.hints = checked.check.hints;
        out.followedLines = checked.followed ? checked.followed.lines : null;
        out.stretches = checked.stretches;

        const settings = base.copy();
        opts.set.forEach(function (item) {
            const eq = item.indexOf("=");
            settings.set(item.slice(0, eq), item.slice(eq + 1));
        });
        const options = changes.slice();
        if (opts.follow) options.push("--follow-limit=1");
        if (opts.allAuto) options.push("--force-mode=auto");
        const res = run(settings, options);
        const outcome = new L.Outcome(rec, res);
        out.run = {
            stops: outcome.stops, permits: outcome.permits, reports: outcome.reports, edges: outcome.edges,
            stopTable: outcome.stopTable(), autoMs: outcome.autoMs, motorMs: outcome.motorMs,
            motorPercent: outcome.motorPercent(), sync: res.sync, syncs: res.syncs, jitter: res.jitter,
            arousalSum: res.arousal.reduce((a, b) => a + b, 0), motorSum: res.motor.reduce((a, b) => a + b, 0),
        };
    } catch (error) {
        if (!(error instanceof L.ReplayError)) throw error;
        out.error = error.message;
    }
    process.stdout.write(JSON.stringify(out) + "\n");
}).catch(function (error) {
    console.error(error);
    process.exitCode = 70;
});
