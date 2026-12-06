/*
 * core.js: runs the firmware's control code, compiled to WebAssembly (replay.wasm), in the page.
 *
 * The module is the same host program as the command line tool's (tools/replay/host.c): it takes
 * a command line, reads the recording's rows from "standard input" and writes the replayed rows
 * to "standard output". Here both are pieces of the module's memory (see ../wasm/libc.c).
 *
 * Before every run the module's memory is put back as it was when it was loaded, so every run
 * starts like a freshly started program.
 */
var ReplayCore = (function () {
    "use strict";

    function Exit(code) {
        this.code = code;
    }

    function Core(instance) {
        this.x = instance.exports;
        this.first = new Uint8Array(this.x.memory.buffer).slice();
        this.stack = this.x.__stack_pointer.value;
    }

    /** bytes: the contents of replay.wasm. Gives a promise of a Core. */
    Core.load = function (bytes) {
        var imports = {
            env: {
                exit: function (code) {
                    throw new Exit(code);
                },
            },
        };
        return WebAssembly.instantiate(bytes, imports).then(function (made) {
            return new Core(made.instance);
        });
    };

    Core.prototype.bytes = function () {
        // Looked up at every use: the buffer is replaced when the memory grows.
        return new Uint8Array(this.x.memory.buffer);
    };

    Core.prototype.reset = function () {
        var memory = this.bytes();
        memory.set(this.first);
        memory.fill(0, this.first.length);
        this.x.__stack_pointer.value = this.stack;
    };

    Core.prototype.text = function (text) {
        var data = new TextEncoder().encode(text + "\0");
        var at = this.x.replay_web_alloc(data.length);
        if (!at) throw new Error("out of memory");
        this.bytes().set(data, at);
        return at;
    };

    Core.prototype.output = function (which, name) {
        var at = this.x.replay_web_output(which, name);
        var size = this.x.replay_web_output_size(which, name);
        return this.bytes().slice(at, at + size);
    };

    /**
     * Run the host program.
     *   args   the command line, without the program's name: ["replay", "--card=-", ...]
     *   input  Uint8Array or null: what the program reads as standard input
     *   files  {name: Uint8Array}: files the program can open by name
     *   wanted names of files the program writes, to give back
     * Gives {code, out: Uint8Array, err: string, files: {name: Uint8Array}}.
     */
    Core.prototype.run = function (args, input, files, wanted) {
        var k;
        for (k = 0; k < args.length; k++) {
            if (args[k].indexOf("\n") >= 0) throw new Error("an argument has a line break in it");
        }
        this.reset();
        var x = this.x;
        var at;
        if (input) {
            at = x.replay_web_input(0, input.length);
            if (!at) throw new Error("out of memory: the recording is too large for this browser");
            this.bytes().set(input, at);
        }
        var names = Object.keys(files || {});
        for (k = 0; k < names.length; k++) {
            at = x.replay_web_input(this.text(names[k]), files[names[k]].length);
            if (!at) throw new Error("out of memory");
            this.bytes().set(files[names[k]], at);
        }
        var code;
        try {
            code = x.replay_web_main(this.text(args.join("\n")));
        } catch (error) {
            if (!(error instanceof Exit)) throw error; // a fault in the module itself
            code = error.code;
        }
        var result = {
            code: code,
            out: this.output(1, 0),
            err: new TextDecoder().decode(this.output(2, 0)),
            files: {},
        };
        for (k = 0; k < (wanted || []).length; k++) {
            result.files[wanted[k]] = this.output(0, this.text(wanted[k]));
        }
        return result;
    };

    return Core;
})();

if (typeof module !== "undefined" && module.exports) module.exports = ReplayCore;
