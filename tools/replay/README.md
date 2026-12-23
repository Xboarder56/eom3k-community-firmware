# Replay tool

Runs the firmware's control code over an SD-card recording, on a computer. How to use it, how to
read what it prints and what it cannot tell you: [doc/Replay.md](../../doc/Replay.md).

```
python3 tools/replay/replay.py check LOG.csv     # does the replay match the recording?
python3 tools/replay/replay.py run LOG.csv --limit 250
python3 tools/replay/replay.py sweep LOG.csv --vary sensitivity_threshold=200:400:50
python3 tools/replay/replay.py report LOG.csv -o report.html
python3 tools/replay/replay.py run LOG.csv --strict   # refuse a damaged file, as check does
python3 tools/replay/test_replay.py                          # the tool's own tests
python3 tools/replay/web/build.py                            # the web page: build/web/index.html
python3 tools/replay/test_web.py                             # the web page's tests
```

| File | What it is |
|---|---|
| `replay.py` | The tool: reads and checks the files, compares, prints. Compiles the host program on first use (into `build/`). |
| `report_html.py` | The page `replay.py report` writes. |
| `tolerant.py` | The settings in a recording (`RecordedSettings`), and the reading with repairs that `run`, `sweep` and `report` use (not `check`, not `--strict`): what it repairs, skips, splits into parts and refuses is listed at its top and in [doc/Replay.md](../../doc/Replay.md#damaged-recordings). `web/src/lib.js` does the same for the page. |
| `host.c` | The host program: clock, pressure, motor and events for the control code; `replay`, and `record` for test data. |
| `wrap_control.c`, `wrap_detection.c`, `wrap_config.c` | Each includes one firmware source file (`src/orgasm_control.c`, `src/orgasm_detection.c`, `src/config.c`) unchanged, and adds access to its private state. |
| `wrap_waves.c` | Includes `src/vibration_modes/waveform_controller.c` unchanged, with a fixed random sequence for Surge's times in place of `random()`. |
| `replay_math.c`, `replay_math.h` | `expf`, `logf` and `powf` for every build, so that all computers and browsers give the same rows. |
| `stubs/` | Stand-ins for the device headers the control code includes. |
| `make_fixture.py` | Writes a synthetic recording, its settings inside, and on request a `config.json`. |
| `make_damaged.py` | Damaged copies of a synthetic recording, one per kind of damage, with what a reading with repairs must make of each. |
| `test_replay.py` | Tests, on synthetic recordings only. |
| `web/build.py` | Builds the web page: compiles the same C files to WebAssembly (clang and wasm-ld) and puts everything into one `index.html`. |
| `web/wasm/` | The few C library functions the host program needs where there is no operating system: memory, text, and "files" that are pieces of memory. |
| `web/src/` | The page: `core.js` runs the WebAssembly module, `lib.js` is what `replay.py` does around it (reading files, the check, the stops), `chart.js` and `ui.js` draw and wire it, `index.html` and `style.css`. Plain JavaScript, no libraries. |
| `web/test/` | Node scripts for `test_web.py`: the module run like the command line program, the page's code on a file, and a browser test (Playwright). |
| `test_web.py` | Tests of the web page, on synthetic recordings only. |
| `test_pages.py` | Tests of `tools/publish_replay_page.sh`, which puts the page on GitHub Pages next to the update feeds (workflow "Replay page", run by hand). |

The firmware files are compiled as they are, so the tool cannot drift from the firmware: change
`src/orgasm_control.c` and the next run of `replay.py` rebuilds with it. Nothing here goes into
the firmware image. `src/util/recording_settings.c`, which makes the settings names of a
recording, is compiled too, for `record`. No real recording is kept in the repository; `web/example/` has a made-up one.
