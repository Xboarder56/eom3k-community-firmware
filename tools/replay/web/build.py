#!/usr/bin/env python3
"""Build the replay web page: one HTML file that runs the firmware's control code in the browser.

    python3 tools/replay/web/build.py            ->  tools/replay/build/web/index.html

The page holds everything it needs (styles, scripts, the control code as WebAssembly, a made-up
example recording) and asks the network for nothing, so it can be opened from a disk or put on
any web server. doc/Replay.md, "The web page", says how to use and host it.

Needs, besides what replay.py needs: clang with the wasm32 target and the wasm-ld linker (LLVM's
lld). Debian/Ubuntu: `sudo apt install clang lld`. macOS: `brew install llvm lld`. Give their
paths with --cc and --ld (or REPLAY_WASM_CC and REPLAY_WASM_LD) if they are not on the PATH.

    --out DIR       where to write index.html (default tools/replay/build/web); the folder then
                    holds the whole page and can be served as it is
    --no-example    leave the example recording out
    --make-example  make web/example/ again (the checked-in example recording and its
                    config.json; synthetic, fixed seed) and stop
    --wasm-only     build only the control code, as DIR/replay.wasm
    --wasm FILE     use this replay.wasm, already built, and only put the page together
"""
import argparse
import base64
import gzip
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.dirname(HERE)
sys.path.insert(0, TOOL)
import replay  # noqa: E402  (the lists of firmware files, and the native build for the example)

ROOT = replay.ROOT
SRC = os.path.join(HERE, "src")
WASM = os.path.join(HERE, "wasm")

# The page's scripts, concatenated in this order into one <script>.
JS_FILES = ["lib.js", "core.js", "chart.js", "ui.js"]

# Memory for the control code's own stack. Rows and text are on the heap, which grows.
STACK_BYTES = 256 * 1024

WASM_CFLAGS = [
    "--target=wasm32", "-O2", "-ffreestanding", "-nostdlibinc", "-fno-math-errno",
    "-fvisibility=hidden", "-mbulk-memory", "-mmutable-globals", "-mnontrapping-fptoint",
]


class BuildError(Exception):
    pass


def _run(command, what):
    try:
        done = subprocess.run(command, capture_output=True, text=True)
    except OSError as error:
        raise BuildError("cannot run %s (%s)" % (command[0], error))
    if done.returncode != 0:
        raise BuildError("%s failed:\n%s" % (what, (done.stderr or done.stdout).strip()))
    return done.stdout


def find_tools(cc=None, ld=None):
    """The compiler and linker for WebAssembly, or a BuildError that says what to install."""
    candidates = [cc or os.environ.get("REPLAY_WASM_CC")] if (cc or os.environ.get("REPLAY_WASM_CC")) else [
        "clang", "/opt/homebrew/opt/llvm/bin/clang", "/usr/local/opt/llvm/bin/clang",
    ]
    compiler = None
    for name in candidates:
        path = shutil.which(name)
        if not path:
            continue
        try:
            targets = subprocess.run([path, "--print-targets"], capture_output=True, text=True).stdout
        except OSError:
            continue
        if "wasm32" in targets:
            compiler = path
            break
    if not compiler:
        raise BuildError(
            "no clang that can compile to WebAssembly was found (tried: %s). Install LLVM's clang "
            "(Debian/Ubuntu: sudo apt install clang lld; macOS: brew install llvm lld) or give its "
            "path with --cc." % ", ".join(candidates)
        )
    linkers = [ld or os.environ.get("REPLAY_WASM_LD")] if (ld or os.environ.get("REPLAY_WASM_LD")) else [
        "wasm-ld", os.path.join(os.path.dirname(os.path.realpath(compiler)), "wasm-ld"),
        "/opt/homebrew/opt/lld/bin/wasm-ld", "/usr/local/opt/lld/bin/wasm-ld",
    ] + ["wasm-ld-%d" % version for version in range(25, 13, -1)]
    for name in linkers:
        path = shutil.which(name)
        if path:
            return compiler, path
    raise BuildError(
        "clang is there (%s) but the WebAssembly linker wasm-ld is not. It is part of LLVM's lld "
        "(Debian/Ubuntu: sudo apt install lld; macOS: brew install lld), or give its path with "
        "--ld." % compiler
    )


def build_wasm(out_path, cc=None, ld=None, quiet=False):
    """Compile the same files as the command line tool, with the small C library of wasm/."""
    compiler, linker = find_tools(cc, ld)
    if not quiet:
        print("Compiling the control code to WebAssembly (%s)..." % compiler, file=sys.stderr)
    sources = [os.path.join(TOOL, name) for name in replay.HOST]
    sources += [os.path.join(ROOT, name) for name in replay.COMPILED]
    sources.append(os.path.join(WASM, "libc.c"))
    flags = WASM_CFLAGS + replay.CFLAGS + ["-include", os.path.join(TOOL, "replay_math.h")]
    flags += ["-I" + os.path.join(WASM, "include")]
    flags += ["-I" + os.path.join(ROOT, include) for include in replay.INCLUDES]
    with tempfile.TemporaryDirectory() as work:
        objects = []
        for k, source in enumerate(sources):
            obj = os.path.join(work, "%02d-%s.o" % (k, os.path.basename(source)[:-2]))
            _run([compiler] + flags + ["-c", source, "-o", obj], "compiling " + os.path.relpath(source, ROOT))
            objects.append(obj)
        os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
        _run(
            [linker, "--no-entry", "--stack-first", "-z", "stack-size=%d" % STACK_BYTES,
             "--export=__stack_pointer", "--strip-all", "-o", out_path] + objects,
            "linking replay.wasm",
        )
    return out_path


def control_keys():
    """The settings the control code reads, as replay.py finds them (no compiled program needed)."""
    names = set()
    for name in replay.WRAPPED[:2] + replay.COMPILED + ["include/vibration_mode_controller.h"]:
        with open(os.path.join(ROOT, name), encoding="utf-8", errors="replace") as handle:
            names.update(re.findall(r"\bConfig\.(\w+)", handle.read()))
    return sorted(names)


EXAMPLE = os.path.join(HERE, "example")
EXAMPLE_CSV = os.path.join(EXAMPLE, "log-example.csv")
EXAMPLE_CONFIG = os.path.join(EXAMPLE, "config.json")


def make_example(csv_path, config_path):
    """Generate the example (make_fixture.py, variant "example", its fixed seed) at these paths."""
    import make_fixture

    make_fixture.make(csv_path, config_path, "example", quiet=True)


def example_files():
    """The page's example recording and its config.json, as bytes: the checked-in files of
    web/example/. They are made, not written by hand; `build.py --make-example` makes them
    again, and test_web.py fails if they differ from a fresh making."""
    try:
        with open(EXAMPLE_CSV, "rb") as handle:
            recording = handle.read()
        with open(EXAMPLE_CONFIG, "rb") as handle:
            config = handle.read()
    except OSError as error:
        raise BuildError("the example is missing (%s); `build.py --make-example` makes it" % error)
    return recording, config


def _b64(data):
    return base64.b64encode(data).decode("ascii")


def _read(path):
    with open(path, encoding="utf-8") as handle:
        return handle.read()


def build_page(wasm_path, out_dir, with_example=True, quiet=False):
    with open(wasm_path, "rb") as handle:
        wasm = handle.read()
    if wasm[:4] != b"\0asm":
        raise BuildError("%s is not a WebAssembly file" % wasm_path)
    meta = {
        "version": os.environ.get("REPLAY_VERSION") or replay.source_version() or "unknown",
        # The firmware this page matches, as that firmware names itself (and its recordings'
        # recording_start), and the commit it was built from.
        "firmware": replay.firmware_version() or "unknown",
        "commit": os.environ.get("REPLAY_COMMIT") or replay.source_commit() or "unknown",
        "controlId": replay.control_id(),
        "controlKeys": control_keys(),
    }
    page = _read(os.path.join(SRC, "index.html"))
    script = "\n".join(_read(os.path.join(SRC, name)) for name in JS_FILES)
    for bad in ("</script", "<!--"):
        if bad in script:
            raise BuildError("the scripts contain \"%s\", which would end the <script> early" % bad)
    example = ""
    if with_example:
        if not quiet:
            print("Making the example recording...", file=sys.stderr)
        recording, config = example_files()
        example = json.dumps({
            "recording": _b64(gzip.compress(recording, 9, mtime=0)),
            "config": config.decode("utf-8"),
        })
    parts = {
        "/*@style*/": _read(os.path.join(SRC, "style.css")),
        "/*@script*/": script,
        # "<" is written as an escape, so that no text inside can end the <script> it sits in.
        "/*@meta*/": json.dumps(meta).replace("<", "\\u003c"),
        "/*@wasm*/": _b64(wasm),
        "/*@example*/": (example or "null").replace("<", "\\u003c"),
    }
    for mark, text in parts.items():
        if page.count(mark) != 1:
            raise BuildError("index.html must contain %s exactly once" % mark)
        page = page.replace(mark, text)
    os.makedirs(out_dir, exist_ok=True)
    out_path = os.path.join(out_dir, "index.html")
    with open(out_path, "w", encoding="utf-8") as handle:
        handle.write(page)
    if not quiet:
        print("%s: %d KB (control code %d KB, id %s, %s)" % (
            out_path, os.path.getsize(out_path) // 1024, len(wasm) // 1024, meta["controlId"],
            "firmware %s (%s)" % (meta["firmware"], meta["commit"])))
    return out_path


def main(argv=None):
    parser = argparse.ArgumentParser(description="Build the replay web page (doc/Replay.md).")
    parser.add_argument("--out", default=os.path.join(TOOL, "build", "web"))
    parser.add_argument("--cc", help="clang with the wasm32 target")
    parser.add_argument("--ld", help="wasm-ld")
    parser.add_argument("--wasm", help="a replay.wasm built earlier: only put the page together")
    parser.add_argument("--wasm-only", action="store_true", help="only build replay.wasm")
    parser.add_argument("--no-example", action="store_true", help="leave the example recording out")
    parser.add_argument("--make-example", action="store_true", help="make web/example/ again")
    parser.add_argument("--quiet", action="store_true")
    args = parser.parse_args(argv)
    try:
        if args.make_example:
            os.makedirs(EXAMPLE, exist_ok=True)
            make_example(EXAMPLE_CSV, EXAMPLE_CONFIG)
            print("Wrote %s and %s" % (EXAMPLE_CSV, EXAMPLE_CONFIG))
            return 0
        if args.wasm_only:
            wasm_path = build_wasm(os.path.join(args.out, "replay.wasm"), args.cc, args.ld, args.quiet)
            if not args.quiet:
                print("%s: %d KB" % (wasm_path, os.path.getsize(wasm_path) // 1024))
            return 0
        if args.wasm:
            build_page(args.wasm, args.out, not args.no_example, args.quiet)
        else:
            # The module goes into the page; it is not left next to it.
            with tempfile.TemporaryDirectory() as work:
                wasm_path = build_wasm(os.path.join(work, "replay.wasm"), args.cc, args.ld, args.quiet)
                build_page(wasm_path, args.out, not args.no_example, args.quiet)
    except (BuildError, replay.ReplayError) as error:
        print("build.py: " + str(error), file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
