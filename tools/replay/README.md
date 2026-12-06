# Replay tool

Runs the firmware's control code over an SD-card recording, on a computer. How to use it, how to
read what it prints and what it cannot tell you: [doc/Replay.md](../../doc/Replay.md).

```
python3 tools/replay/replay.py check LOG.csv config.json     # does the replay match the recording?
python3 tools/replay/replay.py run LOG.csv config.json --limit 250
python3 tools/replay/replay.py sweep LOG.csv config.json --vary sensitivity_threshold=200:400:50
python3 tools/replay/replay.py report LOG.csv config.json -o report.html
python3 tools/replay/test_replay.py                          # the tool's own tests
```

| File | What it is |
|---|---|
| `replay.py` | The tool: reads and checks the files, compares, prints. Compiles the host program on first use (into `build/`). |
| `report_html.py` | The page `replay.py report` writes. |
| `host.c` | The host program: clock, pressure, motor and events for the control code; `replay`, and `record` for test data. |
| `wrap_control.c`, `wrap_detection.c`, `wrap_config.c` | Each includes one firmware source file (`src/orgasm_control.c`, `src/orgasm_detection.c`, `src/config.c`) unchanged, and adds access to its private state. |
| `stubs/` | Stand-ins for the device headers the control code includes. |
| `make_fixture.py` | Writes a synthetic recording and its `config.json`. |
| `test_replay.py` | Tests, on synthetic recordings only. |

The firmware files are compiled as they are, so the tool cannot drift from the firmware: change
`src/orgasm_control.c` and the next run of `replay.py` rebuilds with it. Nothing here goes into
the firmware image, and no recording, real or synthetic, is kept in the repository.
