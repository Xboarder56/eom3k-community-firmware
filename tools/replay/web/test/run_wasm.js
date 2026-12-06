// node run_wasm.js replay.wasm [--in NAME=FILE]... [--out NAME=FILE]... -- <host arguments>
// Runs the WebAssembly build of the host program as the page does: standard input is the
// recording, standard output and the exit code are passed on. For test_web.py, which compares
// the result with the command line tool's host program, byte for byte.
"use strict";
const fs = require("fs");
const path = require("path");
const ReplayCore = require(path.join(__dirname, "..", "src", "core.js"));

const argv = process.argv.slice(2);
const wasm = argv.shift();
const files = {};
const wanted = {};
let repeat = 1;
while (argv.length && argv[0] !== "--") {
    const flag = argv.shift();
    const value = argv.shift();
    if (flag === "--repeat") {
        repeat = parseInt(value, 10);
        continue;
    }
    const eq = value.indexOf("=");
    if (flag === "--in") files[value.slice(0, eq)] = new Uint8Array(fs.readFileSync(value.slice(eq + 1)));
    else if (flag === "--out") wanted[value.slice(0, eq)] = value.slice(eq + 1);
    else throw new Error("unknown option " + flag);
}
argv.shift();

const input = argv.indexOf("--card=-") >= 0 ? new Uint8Array(fs.readFileSync(0)) : null;
ReplayCore.load(fs.readFileSync(wasm)).then(function (core) {
    let result;
    // --repeat N: the Nth run on one module must give what the first gives.
    for (let k = 0; k < repeat; k++) result = core.run(argv, input, files, Object.keys(wanted));
    for (const name of Object.keys(wanted)) fs.writeFileSync(wanted[name], result.files[name]);
    process.stderr.write(result.err);
    fs.writeSync(1, result.out);
    process.exitCode = result.code;
}).catch(function (error) {
    console.error(error);
    process.exitCode = 70;
});
